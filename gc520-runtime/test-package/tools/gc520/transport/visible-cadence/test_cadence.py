# SPDX-License-Identifier: MIT
import copy,json,unittest
from pathlib import Path
from verify_cadence import validate,FEATURES

def margins(d):
 for i,f in enumerate(d['frames']):
  f['reused_release_receive_ns']=d['frames'][i-2]['release_receive_ns'] if i>=2 else 0
  f['advisory_deadline_ns']=d['frames'][i-1]['presentation_ns']+d['frames'][i-1]['refresh_ns']-7000000 if i else 0
  for key,time in [('enqueue_margin_ns','commit_ns'),('flush_margin_ns','flush_ns')]:f[key]=f['advisory_deadline_ns']-f[time] if i else 0

def fixture():
 c=json.loads(Path(__file__).with_name('capture-contract.json').read_text())
 d={k:0 for k in ['error','cleanup_error','producer_stop_error','producer_sync_error','producer_unmap_error','event_clock_error']}
 d.update({k:333 for k in ['count','submissions','source_imports','source_releases','commits','presented','producer_pushed','producer_pulled','producer_released','producer_release_calls']})
 d.update(case=589827,state=7,registry_mask=31,outputs=1,seats=1,clock_id=1,peer_pid=8462,peer_uid=1000,render_opens=1,render_close_calls=1,producer_read_start=4,producer_read_end=4,producer_readbacks=4,input_sha256=c['input_sha256'],frames=[],slots=[],memory_context=[],synthetic=True,measured_first=32,measured_count=300,repaint_window_assumed_ns=7000000,advisory_deadline_is_server_processing_proof=False)
 for k in ['setup_complete','private_cleanup_called','roles_destroyed','role_removed_acknowledged','restored_sync','buffer_objects_destroyed','producer_finished','producer_eos','observer_required','linear_xrgb']:d[k]=True
 for k in ['panel60_qualified','replacement_presentation_observed']:d[k]=False
 for i in range(333):
  t=1000000000+i*16666666;diag=i in [0,332]
  f=dict(index=i,slot=i%2,generation=i+1,pts_ns=i*1000000000//60,stage=9,diagnostic=diag,acquire_attempts=1,fence_status=1,pixel_match=diag,source_unchanged=diag,source_crc32=c['predictions'][i%32]['source_crc32'] if diag else 0,target_crc32=c['predictions'][i%32]['target_crc32'] if diag else 0,mismatches=0,guards=0,kind=15,presented=1,discarded=0,acquire_begin_ns=t+1000000,source_ready_ns=t+2000000,submit_ns=t+3000000,fence_ns=t+9000000,owner_read_begin_ns=t+9010000 if diag else 0,owner_read_end_ns=t+9020000 if diag else 0,compare_end_ns=t+9030000 if diag else 0,source_snapshot_end_ns=t+9040000 if diag else 0,source_retired_ns=t+9200000,commit_ns=t+9300000,flush_ns=t+9350000,presentation_ns=t+16666666,presentation_receive_ns=t+16766666,sequence=900000+i,source_device=10,source_inode=300+i%11,refresh_ns=16666666,release_receive_ns=t+33433332)
  d['frames'].append(f)
 for i in range(2):
  count=167 if i==0 else 166;reads=2 if i==0 else 0
  d['slots'].append(dict(slot=i,commits=count,releases=count,phase=0,allocations=1,mappings=1,exports=1,read_start=reads,read_end=reads,core=1,model=0x520,revision=0x5341,product=0x5202,customer=0,eco=0,features=FEATURES.copy(),target_device=10,target_inode=201+i))
 for i,t in enumerate([1000000000,d['frames'][10]['source_ready_ns']+1,d['frames'][-1]['release_receive_ns']+1]):d['memory_context'].append(dict(phase=i,valid=True,timestamp_ns=t,CmaTotal_kB=131072,CmaFree_kB=9664,MemAvailable_kB=1100000))
 margins(d);return d

class CadenceTests(unittest.TestCase):
 def setUp(self):self.d=fixture()
 def good(self):return validate(self.d,0,allow_test=True)
 def reject(self):
  with self.assertRaises(ValueError):self.good()
 def test_reference(self):
  result=self.good();self.assertEqual(result['measured_intervals'],299);self.assertFalse(result['panel60_qualified']);self.assertAlmostEqual(result['presented_rate_hz'],60,places=4)
 def test_synthetic_external_exit(self):
  with self.assertRaises(ValueError):validate(self.d,0)
  for value in [1,3,124,137,-15]:
   with self.assertRaises(ValueError):validate(self.d,value,allow_test=True)
 def test_top_fields(self):
  for key,value in list(self.d.items()):
   if key in ['frames','slots','memory_context','synthetic']:continue
   self.d[key]=(not value) if type(value) is bool else value+1 if type(value) is int else 'bad'
   with self.subTest(key=key):self.reject()
   self.d[key]=value
 def test_every_frame_identity_and_zero_copy(self):
  for i,f in enumerate(self.d['frames']):
   for key in ['generation','pts_ns','kind']:
    value=f[key];f[key]=value+1
    with self.subTest(i=i,key=key):self.reject()
    f[key]=value
 def test_diagnostic_boundaries(self):
  for i in [0,1,31,32,331,332]:
   f=self.d['frames'][i]
   for key in ['diagnostic','pixel_match','source_unchanged','target_crc32','source_crc32','mismatches','guards','stage','fence_status','discarded','slot']:
    value=f[key];f[key]=(not value) if type(value) is bool else value+1
    with self.subTest(i=i,key=key):self.reject()
    f[key]=value
 def test_measured_readback_and_false_claim(self):
  for key in ['owner_read_begin_ns','owner_read_end_ns','compare_end_ns','source_snapshot_end_ns']:
   self.d['frames'][32][key]=1;self.reject();self.d['frames'][32][key]=0
  self.d['producer_readbacks']=66;self.reject()
 def test_presentation_skip(self):
  for f in self.d['frames'][100:]:f['sequence']+=1
  self.reject()
 def test_single_interval_miss(self):
  self.d['frames'][100]['presentation_ns']+=2000000;self.d['frames'][100]['presentation_receive_ns']+=2000000;margins(self.d);self.reject()
 def test_mean_cadence(self):
  for i,f in enumerate(self.d['frames']):
   delta=i*350000;f['presentation_ns']+=delta;f['presentation_receive_ns']+=delta
  self.d['memory_context'][2]['timestamp_ns']=max(max(f['release_receive_ns'],f['presentation_receive_ns']) for f in self.d['frames'])+1
  margins(self.d);self.reject()  # individual intervals remain inside10%; mean fails1%.
 def test_only_300_window_measured(self):
  # Long diagnostic/out-of-window intervals do not inflate/deflate measured rate.
  for f in self.d['frames'][:32]:f['sequence']-=10
  self.d['frames'][0]['sequence']-=1
  self.assertEqual(self.good()['measured_presentations'],300)
 def test_release_and_margin_records(self):
  self.d['frames'][32]['reused_release_receive_ns']+=1;self.reject()
  self.d=fixture();self.d['frames'][30]['release_receive_ns']=self.d['frames'][32]['submit_ns']+1;margins(self.d);self.reject()
  self.d=fixture();self.d['frames'][32]['enqueue_margin_ns']+=1;self.reject()
 def test_middle_not_pixel_proof(self):
  self.d['frames'][40]['pixel_match']=True;self.reject()
 def test_profile_memory_alias(self):
  self.d['slots'][0]['customer']=0x204;self.reject()
  self.d=fixture();self.d['slots'][1]['target_inode']=self.d['slots'][0]['target_inode'];self.reject()
  self.d=fixture();self.d['memory_context'][1]['timestamp_ns']=1;self.reject()
 def test_boolean_not_integer(self):
  self.d['frames'][32]['acquire_attempts']=True;self.reject()
 def test_release_after_final_diagnostic(self):
  self.d['slots'][0]['releases']-=1;self.reject()
if __name__=='__main__':unittest.main()
