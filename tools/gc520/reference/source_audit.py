#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Inspect pinned legacy source as DATA. Never compile/run legacy code or touch DRM.

This deliberately limited expression decoder covers selected constant state
writes in one reviewed example. It is not a C interpreter or GPU emulator.
"""
import argparse
import ast
import hashlib
import json
import os
from pathlib import Path
import re
import stat

HERE = Path(__file__).resolve().parent
MAX_INPUT = 1024 * 1024


def read_pinned(root, name, record):
    rel = Path(name)
    if rel.is_absolute() or '..' in rel.parts:
        raise ValueError('non-relative source path')
    fd = os.open(root / rel, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK)
    try:
        before = os.fstat(fd)
        if not stat.S_ISREG(before.st_mode) or not 0 < before.st_size <= MAX_INPUT:
            raise ValueError('source is not a bounded regular file')
        chunks = bytearray()
        while len(chunks) <= MAX_INPUT:
            chunk = os.read(fd, min(65536, MAX_INPUT + 1 - len(chunks)))
            if not chunk:
                break
            chunks.extend(chunk)
        after = os.fstat(fd)
        if ((before.st_ino, before.st_size, before.st_mtime_ns, before.st_ctime_ns) !=
                (after.st_ino, after.st_size, after.st_mtime_ns, after.st_ctime_ns)):
            raise ValueError('source changed during read')
        body = bytes(chunks)
        if len(body) != record['bytes'] or hashlib.sha256(body).hexdigest() != record['sha256']:
            raise ValueError('source differs from reviewed snapshot: ' + name)
        return body.decode('utf-8')
    finally:
        os.close(fd)


class Constants:
    def __init__(self, header):
        self.objects = {n: int(v, 0) for n, v in re.findall(
            r'^#define\s+(\w+)\s+(0x[0-9a-fA-F]+|[0-9]+)\s*$', header, re.M)}
        self.functions = dict(re.findall(r'^#define\s+(\w+)\(x\)\s+([^\n]+)$', header, re.M))

    def value(self, expression, local=None, depth=0):
        if depth > 32 or len(expression) > 8192:
            raise ValueError('expression limit')
        tree = ast.parse('(' + expression.strip() + ')', mode='eval')
        if sum(1 for _ in ast.walk(tree)) > 512:
            raise ValueError('expression node limit')

        def visit(node, nesting=0):
            if nesting > 64:
                raise ValueError('expression nesting limit')
            if isinstance(node, ast.Constant) and type(node.value) is int:
                out = node.value
            elif isinstance(node, ast.Name):
                values = {**self.objects, **(local or {})}
                if node.id not in values:
                    raise ValueError('unknown constant: ' + node.id)
                out = values[node.id]
            elif isinstance(node, ast.BinOp) and isinstance(node.op, (ast.BitOr, ast.BitAnd, ast.LShift, ast.RShift)):
                left, right = visit(node.left, nesting + 1), visit(node.right, nesting + 1)
                if isinstance(node.op, (ast.LShift, ast.RShift)) and right >= 32:
                    raise ValueError('shift outside u32')
                if isinstance(node.op, ast.BitOr): out = left | right
                elif isinstance(node.op, ast.BitAnd): out = left & right
                elif isinstance(node.op, ast.LShift): out = left << right
                else: out = left >> right
            elif (isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and
                  len(node.args) == 1 and not node.keywords and node.func.id in self.functions):
                out = self.value(self.functions[node.func.id], {'x': visit(node.args[0], nesting + 1)}, depth + 1)
            else:
                raise ValueError('unsupported expression syntax')
            if type(out) is not int or not 0 <= out <= 0xffffffff:
                raise ValueError('constant outside u32')
            return out

        return visit(tree.body)


def state_calls(source):
    # This recognizer is valid only for the hash-pinned example's coding style.
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', source, flags=re.S)
    for match in re.finditer(r'\betna_set_state\s*\(', text):
        start, level, end = match.end(), 1, match.end()
        while end < len(text) and level:
            if end - start > 16384:
                raise ValueError('call too large')
            if text[end] == '(': level += 1
            elif text[end] == ')': level -= 1
            if level > 64: raise ValueError('call nesting limit')
            end += 1
        if level:
            raise ValueError('unclosed state call')
        body, parts, level, last = text[start:end-1], [], 0, 0
        for index, char in enumerate(body):
            if char == '(': level += 1
            elif char == ')': level -= 1
            elif char == ',' and level == 0:
                parts.append(body[last:index].strip()); last = index + 1
        parts.append(body[last:].strip())
        if len(parts) != 3 or parts[0] != 'ctx':
            raise ValueError('unexpected state call shape')
        yield parts[1], parts[2]


def selected_states(source, constants, names):
    states = {}
    for name, expression in state_calls(source):
        if name not in names:
            continue
        if name in states:
            raise ValueError('duplicate selected register: ' + name)
        states[name] = {'register': f'0x{constants.value(name):08x}',
                        'value': f'0x{constants.value(expression):08x}',
                        'expression': expression}
    if set(states) != set(names):
        raise ValueError('missing selected register')
    return states


def inspect(root):
    contract = json.loads((HERE / 'source-contract.json').read_text())
    text = {name: read_pinned(root, name, record) for name, record in contract['files'].items()}
    constants = Constants(text['src/etnaviv/state_2d.xml.h'])
    expected = contract['alpha_reference_state']
    states = selected_states(text['attic/test2d/bitblt2d_alpha.c'], constants, expected)
    if any({k: states[name][k] for k in ('register', 'value')} != value for name, value in expected.items()):
        raise ValueError('legacy alpha reference state differs from independent fixture')
    return contract, states


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--emit-c-check', action='store_true', help='print constant assertions; no execution')
    args = parser.parse_args()
    contract, states = inspect(args.source)
    if args.emit_c_check:
        print('#include "state_2d.xml.h"')
        for name, state in states.items():
            expr = ' '.join(state['expression'].split())
            print(f'_Static_assert({name} == {state["register"]}u, "{name} register");')
            print(f'_Static_assert(({expr}) == {state["value"]}u, "{name}");')
    else:
        print(json.dumps({'schema': 1, 'source_commit': contract['commit'],
                          'scope': 'legacy reference state only; not UI lowering or GPU qualification',
                          'device_transport': False, 'source_executed': False,
                          'alpha_reference_state': states}, indent=2, sort_keys=True))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, KeyError, SyntaxError) as error:
        raise SystemExit('REFUSED: ' + str(error))
