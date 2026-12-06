"""Pure layout and scalar-score fixtures; no GI, camera, pipeline or backlight."""
import importlib.util
from pathlib import Path
import unittest
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('presence_diagnostic', ROOT/'scripts/camera/diagnose-presence.py')
DIAG = importlib.util.module_from_spec(spec);spec.loader.exec_module(DIAG)


class PresenceDiagnostic(unittest.TestCase):
    def test_native_comparator_is_mmap_and_gray_keeps_original_auto_path(self):
        args=SimpleNamespace(mode='native',io_mode=None,input_width=1920,input_height=1080,
                             input_fps=30,width=96,height=72)
        self.assertIn('io-mode=mmap',DIAG.pipeline_description(args))
        args.mode='gray';text=DIAG.pipeline_description(args)
        self.assertIn('io-mode=auto ! videoconvert',text)
        self.assertNotIn('format=UYVY',text)
        args.io_mode='mmap';self.assertIn('io-mode=mmap',DIAG.pipeline_description(args))

    def test_gray_row_padding_is_not_interpreted_as_pixels(self):
        data=bytearray([255]*8*6)
        for y in range(6):
            for x in range(4):data[y*8+x]=10+x+y*4
        grid=DIAG.sample_grid(data,'GRAY8',4,6,8,gx=2,gy=2)
        self.assertEqual(list(grid),[19,20,27,28])
        for y in range(6):data[y*8+4:y*8+8]=bytes(4)
        self.assertEqual(DIAG.sample_grid(data,'GRAY8',4,6,8,gx=2,gy=2),grid)

    def test_uyvy_expected_and_alternate_parities_remain_distinct(self):
        data=bytearray([254]*140)
        for y in range(6):
            for x in range(8):
                data[3+y*20+2*x]=128
                data[3+y*20+2*x+1]=20+y*8+x
        luma=DIAG.sample_grid(data,'UYVY',8,6,20,3,gx=4,gy=3)
        alternate=DIAG.sample_grid(data,'UYVY',8,6,20,3,gx=4,gy=3,parity=0)
        self.assertEqual(set(alternate),{128});self.assertNotEqual(luma,alternate)
        self.assertEqual(luma[0],29)

    def test_bad_extent_stride_format_or_grid_fails(self):
        cases=[('GRAY8',8,6,7,0,2,2),('GRAY8',8,6,8,10,2,2),
               ('UYVY',7,6,16,0,2,2),('NV12',8,6,8,0,2,2),
               ('GRAY8',8,6,-8,0,2,2),('GRAY8',8,6,8,0,0,2)]
        for fmt,w,h,stride,offset,gx,gy in cases:
            with self.subTest(case=(fmt,w,h,stride,offset,gx,gy)),self.assertRaises(ValueError):
                DIAG.sample_grid(bytes(48),fmt,w,h,stride,offset,gx,gy)

    def test_uniform_exposure_shift_is_separate_from_local_residual(self):
        before=bytes([80]*768);after=bytes([110]*768)
        result=DIAG.scalar_metrics(after,before)['difference']
        self.assertEqual(result['mean_abs'],30)
        self.assertEqual(result['changed_pct_gt20'],100)
        self.assertEqual(result['median_residual_changed_pct_gt20'],0)

    def test_small_region_can_be_lost_by_whole_frame_mean(self):
        before=bytes([80]*768);after=bytearray(before)
        for y in range(3):
            for x in range(3):after[y*32+x]=160
        result=DIAG.scalar_metrics(bytes(after),before)['difference']
        self.assertLess(result['mean_abs'],1)
        self.assertGreater(result['median_residual_changed_pct_gt20'],1)
        self.assertEqual(result['max_3x3_mean_abs_residual'],80)

    def test_constant_pixels_same_hash_and_no_raw_grid_export(self):
        grid=bytes([80]*768);result=DIAG.scalar_metrics(grid,grid)
        self.assertEqual(result['difference']['mean_abs'],0)
        self.assertEqual(result['sample_hash'],DIAG.scalar_metrics(grid)['sample_hash'])
        self.assertNotIn('pixels',result);self.assertNotIn('grid',result)


if __name__=='__main__':unittest.main()
