# SPDX-License-Identifier: MIT
import hashlib
from pathlib import Path
import tempfile
import unittest
from source_audit import Constants, read_pinned, selected_states

HEADER = '''#define REGISTER 0x1280
#define FIELD__SHIFT 24
#define FIELD__MASK 0x07000000
#define FIELD(x) (((x) << FIELD__SHIFT) & FIELD__MASK)
#define ONE 0x1
#define TWO 0x2
'''


class SourceAudit(unittest.TestCase):
    def test_multiline_field_expression_matches_hand_calculated_word(self):
        self.assertEqual(Constants(HEADER).value('FIELD(TWO) |\n ONE'), 0x02000001)

    def test_executable_syntax_is_never_evaluated(self):
        c = Constants(HEADER)
        for text in ("__import__('os')", '(lambda: 1)()', 'ONE.real', '[ONE][0]', 'ONE + TWO'):
            with self.subTest(text=text), self.assertRaises(ValueError):
                c.value(text)

    def test_unknown_names_overflow_and_shift_limits_refuse(self):
        c = Constants(HEADER)
        for text in ('UNKNOWN', '1 << 32', '0x100000000', '-1'):
            with self.subTest(text=text), self.assertRaises(ValueError): c.value(text)

    def test_recursive_macros_are_bounded(self):
        c = Constants(HEADER + '#define RECURSE(x) RECURSE(x)\n')
        with self.assertRaisesRegex(ValueError, 'limit'): c.value('RECURSE(ONE)')

    def test_selected_call_comments_and_exact_value(self):
        states = selected_states('etna_set_state(ctx, REGISTER, /* test */ FIELD(TWO) | ONE);',
                                 Constants(HEADER), ['REGISTER'])
        self.assertEqual(states['REGISTER']['register'], '0x00001280')
        self.assertEqual(states['REGISTER']['value'], '0x02000001')

    def test_duplicate_and_missing_registers_refuse(self):
        text = 'etna_set_state(ctx, REGISTER, ONE);'
        for source in (text + text, ''):
            with self.assertRaises(ValueError): selected_states(source, Constants(HEADER), ['REGISTER'])

    def test_nonconstant_selected_state_refuses(self):
        with self.assertRaises(ValueError):
            selected_states('etna_set_state(ctx, REGISTER, width);', Constants(HEADER), ['REGISTER'])

    def test_source_identity_mismatch_refuses(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); (root / 'input').write_bytes(b'abc')
            record = {'bytes': 3, 'sha256': hashlib.sha256(b'abc').hexdigest()}
            self.assertEqual(read_pinned(root, 'input', record), 'abc')
            (root / 'input').write_bytes(b'abd')
            with self.assertRaises(ValueError): read_pinned(root, 'input', record)


if __name__ == '__main__':
    unittest.main()
