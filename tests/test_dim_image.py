"""Dim source/package/liveness faults with regular files; no camera/backlight/units."""
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

REPO=Path(__file__).resolve().parents[1]
def load(name,path):
    loader=importlib.machinery.SourceFileLoader(name,str(REPO/path))
    spec=importlib.util.spec_from_loader(name,loader)
    m=importlib.util.module_from_spec(spec);loader.exec_module(m);return m
DIM=load('dim_source','services/lumenos-dim/lumenos-dim.py')
CAM=load('dim_cam','services/lumenos-dim/lumenos-presence-cam.py')
PREP=load('dim_prepare','image/prepare-dim.py')


class DimImage(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        with patch.dict(os.environ,{},clear=True):
            self.cfg=DIM.load_conf(str(REPO/'services/lumenos-dim/dim.conf'))
        self.cfg.update(PRESENCE_FILE=str(self.root/'presence'),SOURCE_HEARTBEAT_FILE=str(self.root/'health'))

    def test_real_config_inline_comments_are_numeric(self):
        self.assertEqual(float(self.cfg['FULL_PCT']),100)
        self.assertEqual(self.cfg['BACKLIGHT_PATH'],'auto')

    def test_bad_numeric_config_refuses(self):
        for value in ('nan','inf','-1','bad'):
            with patch.dict(os.environ,{'POLL_MS':value}),self.assertRaises(ValueError):
                DIM.load_conf(str(REPO/'services/lumenos-dim/dim.conf'))

    def test_missing_invalid_or_dead_feeder_stays_full(self):
        self.assertEqual(DIM.presence_mode(self.cfg,1000,100),'full')
        (self.root/'presence').write_text('800')
        for value in ('nan','inf','bad','90','101'):
            (self.root/'health').write_text(value)
            self.assertEqual(DIM.presence_mode(self.cfg,1000,100),'full')

    def test_live_stillness_dims_but_motion_wakes(self):
        (self.root/'health').write_text('99')
        for timestamp,mode in ((999,'full'),(945,'predim'),(900,'off'),(1100,'full')):
            (self.root/'presence').write_text(str(timestamp))
            self.assertEqual(DIM.presence_mode(self.cfg,1000,100),mode)

    def test_restore_uses_configured_backlight_not_shell_first_entry(self):
        (self.root/'max_brightness').write_text('100');(self.root/'brightness').write_text('0')
        (self.root/'bl_power').write_text('4')
        cfg=dict(self.cfg,BACKLIGHT_PATH=str(self.root))
        with patch.object(DIM,'load_conf',return_value=cfg),patch.object(sys,'argv',['dim','--restore']):
            DIM.main()
        self.assertEqual((self.root/'brightness').read_text(),'100')
        self.assertEqual((self.root/'bl_power').read_text(),'0')

    def test_camera_cannot_fall_back_to_raw_sensor(self):
        with patch.object(CAM,'DEV','/dev/video0'),self.assertRaisesRegex(ValueError,'loopback'):
            CAM.main()

    def test_packaged_units_gated_no_shared_runtime_deletion_or_restart_loop(self):
        receipt=PREP.install(self.root)
        for name,record in receipt['files'].items():
            self.assertEqual((self.root/name).stat().st_mode&0o777,record['mode'])
        for unit,marker in (('lumenos-dim','enable-dim-prototype'),('lumenos-presence-cam','enable-presence-cam-prototype')):
            text=(self.root/'etc/systemd/system'/f'{unit}.service').read_text()
            self.assertIn('ConditionPathExists=/etc/lumenos/sensors/'+marker,text)
            self.assertIn('Restart=no',text);self.assertNotIn('RuntimeDirectory=lumenos',text)
            self.assertFalse((self.root/'etc/lumenos/sensors'/marker).exists())

    def test_packager_refuses_destination_symlink(self):
        (self.root/'opt').symlink_to(self.root/'escape')
        with self.assertRaisesRegex(ValueError,'symlink'):PREP.install(self.root)


if __name__=='__main__':unittest.main()
