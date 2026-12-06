"""Opt-in media graph/session/fd fixtures; no GStreamer or display execution."""
import importlib.machinery
import importlib.util
import json
import os
from pathlib import Path
import stat
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[1]
loader=importlib.machinery.SourceFileLoader('managed_media',str(ROOT/'rootfs/overlay/usr/local/sbin/lumenos-media-play'))
spec=importlib.util.spec_from_loader(loader.name,loader)
MEDIA=importlib.util.module_from_spec(spec);loader.exec_module(MEDIA)


class ManagedMedia(unittest.TestCase):
    def setUp(self):
        self.health={'state':'ready','uid':1000,'socket':'/run/user/1000/wayland-lumenos',
                     'graphics_profile':'mesa-26.3.1-nv12-r1'}
        self.selected={'id':'mesa-26.3.1-nv12-r1','environment':{'LD_LIBRARY_PATH':'/opt/pinned/lib'}}
        self.runtime=SimpleNamespace(st_uid=1000,st_mode=stat.S_IFDIR|0o700)

    def test_fixed_graph_fd_and_no_decoder_converter_fallback(self):
        command=MEDIA.playback_command(17)
        self.assertIn('location=/proc/self/fd/17',command)
        self.assertIn('v4l2slh264dec',command)
        self.assertIn('video/x-raw(memory:DMABuf),format=DMA_DRM,drm-format=NV12',command)
        self.assertIn('max-size-buffers=3',command)
        for name in ('decodebin','videoconvert','glupload','glvideoflip'):self.assertNotIn(name,command)

    def test_prototype_marker_absence_and_untrusted_marker_refuse(self):
        with tempfile.TemporaryDirectory()as tmp:
            root=Path(tmp);marker=root/'enable-player-prototype'
            with self.assertRaisesRegex(ValueError,'absent'):
                MEDIA.require_prototype(marker,os.geteuid(),root)
            marker.write_text('');marker.chmod(0o644)
            MEDIA.require_prototype(marker,os.geteuid(),root)
            marker.chmod(0o666)
            with self.assertRaises(ValueError):MEDIA.require_prototype(marker,os.geteuid(),root)
            marker.unlink();marker.symlink_to(root/'elsewhere')
            with self.assertRaises(ValueError):MEDIA.require_prototype(marker,os.geteuid(),root)

    def test_disabled_prototype_refuses_before_control_queries(self):
        with patch.object(MEDIA.os,'geteuid',return_value=1000),\
                patch.object(MEDIA,'require_prototype',side_effect=ValueError('absent')),\
                patch.object(MEDIA.subprocess,'run')as run,\
                patch.object(sys,'argv',['media','--clip','/unused.mp4']):
            with self.assertRaisesRegex(ValueError,'absent'):MEDIA.main()
        run.assert_not_called()

    def test_candidate_environment_after_cleanup(self):
        poison={'LD_AUDIT':'evil','ETNA_MESA_DEBUG':'evil','DRI_PRIME':'1',
                'GST_PLUGIN_PATH':'evil','WAYLAND_DISPLAY':'wrong'}
        env=MEDIA.environment(self.health,self.selected,poison,1000,self.runtime)
        self.assertEqual(env['LD_LIBRARY_PATH'],'/opt/pinned/lib')
        self.assertEqual(env['WAYLAND_DISPLAY'],'wayland-lumenos')
        for name in ('LD_AUDIT','ETNA_MESA_DEBUG','DRI_PRIME','GST_PLUGIN_PATH'):self.assertNotIn(name,env)

    def test_wrong_user_stale_session_and_stock_profile_refuse(self):
        cases=[({**self.health,'state':'failed'},self.selected,1000,self.runtime),
               (self.health,{'id':'stock'},1000,self.runtime),
               (self.health,self.selected,0,self.runtime),
               ({**self.health,'socket':'/wrong'},self.selected,1000,self.runtime),
               (self.health,self.selected,1000,SimpleNamespace(st_uid=1000,st_mode=stat.S_IFDIR|0o755))]
        for health,selected,uid,info in cases:
            with self.assertRaises(ValueError):MEDIA.environment(health,selected,{},uid,info)

    def test_control_queries_clean_and_clip_retained_by_fd(self):
        with tempfile.TemporaryDirectory()as tmp:
            clip=Path(tmp)/'a ! unusual name.mp4';clip.write_bytes(b'fixture')
            replies=[SimpleNamespace(stdout=json.dumps(self.health)),SimpleNamespace(stdout=json.dumps(self.selected))]
            with patch.object(MEDIA.os,'geteuid',return_value=1000),\
                    patch.object(MEDIA,'require_prototype'),\
                    patch.object(MEDIA.subprocess,'run',side_effect=replies)as run,\
                    patch.object(MEDIA,'environment',return_value={'SAFE':'1'}),\
                    patch.object(MEDIA.Path,'lstat',side_effect=[self.runtime,clip.stat()]),\
                    patch.object(MEDIA.os,'execve')as execute,\
                    patch.dict(os.environ,{'LD_AUDIT':'evil'}),\
                    patch.object(sys,'argv',['media','--clip',str(clip)]):
                MEDIA.main()
            for call in run.call_args_list:
                self.assertEqual(set(call.kwargs['env']),{'PATH','LANG','LC_ALL'})
            command=execute.call_args.args[1]
            self.assertNotIn(str(clip),command)
            self.assertTrue(any(value.startswith('location=/proc/self/fd/')for value in command))


if __name__=='__main__':unittest.main()
