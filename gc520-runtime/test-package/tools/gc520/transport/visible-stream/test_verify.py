import copy,json,unittest
from pathlib import Path
from verify_stream import validate,FEATURES
class StreamSavedTests(unittest.TestCase):
 def setUp(self):
  c=json.loads(Path(__file__).with_name('capture-contract.json').read_text())
  d={k:0 for k in ['error','cleanup_error','producer_stop_error','producer_sync_error','producer_unmap_error','event_clock_error']}
  d.update({k:33 for k in ['count','submissions','source_imports','source_releases','commits','presented','producer_pushed','producer_pulled','producer_released','producer_release_calls']})
  d.update(case=589826,state=7,registry_mask=31,outputs=1,seats=1,clock_id=1,peer_pid=8462,peer_uid=1000,render_opens=1,render_close_calls=1,producer_read_start=66,producer_read_end=66,producer_readbacks=66,input_sha256=c['input_sha256'],frames=[],slots=[],memory_context=[],synthetic=True)
  for k in ['setup_complete','private_cleanup_called','roles_destroyed','role_removed_acknowledged','restored_sync','buffer_objects_destroyed','producer_finished','producer_eos','observer_required','linear_xrgb']:d[k]=True
  for k in ['panel60_qualified','replacement_presentation_observed']:d[k]=False
  for i in range(33):
   t=1000000000+i*1000000000
   f=dict(index=i,slot=i%2,generation=i+1,pts_ns=i*1000000000//60,stage=9,fence_status=1,pixel_match=True,source_unchanged=True,source_crc32=c['predictions'][i%32]['source_crc32'],target_crc32=c['predictions'][i%32]['target_crc32'],mismatches=0,guards=0,kind=15,presented=1,discarded=0,source_ready_ns=t+100000000,submit_ns=t+200000000,fence_ns=t+210000000,owner_read_begin_ns=t+211000000,owner_read_end_ns=t+212000000,compare_end_ns=t+213000000,source_snapshot_end_ns=t+214000000,source_retired_ns=t+220000000,commit_ns=t+230000000,flush_ns=t+231000000,presentation_ns=t+250000000,sequence=900000+i*60,source_device=10,source_inode=300+i%11,refresh_ns=16666666,release_receive_ns=t+1260000000)
   d['frames'].append(f)
  for i in range(2):
   n=17 if i==0 else 16
   d['slots'].append(dict(slot=i,commits=n,releases=n,phase=0,allocations=1,mappings=1,exports=1,read_start=n,read_end=n,core=1,model=0x520,revision=0x5341,product=0x5202,customer=0,eco=0,features=FEATURES.copy(),target_device=10,target_inode=201+i))
  for i,t in enumerate([1000000000,d['frames'][10]['source_ready_ns']+1,40000000000]):d['memory_context'].append(dict(phase=i,valid=True,timestamp_ns=t,CmaTotal_kB=131072,CmaFree_kB=60000,MemAvailable_kB=1000000))
  self.d=d
 def good(self,d=None):return validate(self.d if d is None else d,0,allow_test=True)
 def test_reference_fixture(self):self.assertEqual(self.good()['frames'],33);self.assertFalse(self.good()['cadence_evaluated'])
 def test_synthetic_refused(self):
  with self.assertRaises(ValueError):validate(self.d,0)
 def test_bad_exit(self):
  for e in [1,3,124,137,-15]:
   with self.assertRaises(ValueError):validate(self.d,e,allow_test=True)
 def test_every_top_scalar(self):
  for key,value in self.d.items():
   if key in ['frames','slots','memory_context','synthetic']:continue
   d=copy.deepcopy(self.d);d[key]=(not value) if type(value) is bool else value+1 if type(value) is int else 'bad'
   with self.subTest(key=key):
    with self.assertRaises(ValueError):self.good(d)
 def test_every_frame_oracle_and_counter(self):
  for i in range(33):
   for key in ['index','slot','generation','pts_ns','stage','fence_status','pixel_match','source_unchanged','source_crc32','target_crc32','mismatches','guards','kind','presented','discarded']:
    d=copy.deepcopy(self.d);v=d['frames'][i][key];d['frames'][i][key]=(not v) if type(v) is bool else v+1
    with self.subTest(i=i,key=key):
     with self.assertRaises(ValueError):self.good(d)
 def test_readback_stage_order(self):
  keys=['owner_read_begin_ns','owner_read_end_ns','compare_end_ns','source_snapshot_end_ns']
  for i in range(33):
   for key in keys:
    for value in [0,1,self.d['frames'][i]['source_retired_ns']+1]:
     d=copy.deepcopy(self.d);d['frames'][i][key]=value
     with self.subTest(i=i,key=key,value=value):
      with self.assertRaises(ValueError):self.good(d)
 def test_reuse_before_release(self):
  d=copy.deepcopy(self.d);d['frames'][2]['submit_ns']=d['frames'][0]['release_receive_ns']-1
  with self.assertRaises(ValueError):self.good(d)
 def test_missing_release_and_bad_namespace_counts(self):
  d=copy.deepcopy(self.d);d['slots'][0]['releases']-=1
  with self.assertRaises(ValueError):self.good(d)
  self.d['render_opens']=2
  with self.assertRaises(ValueError):self.good()
 def test_profiles_and_storage_alias(self):
  for slot in range(2):
   for bit in range(13):
    d=copy.deepcopy(self.d);d['slots'][slot]['features'][bit]^=1
    with self.assertRaises(ValueError):self.good(d)
  self.d['slots'][1]['target_inode']=self.d['slots'][0]['target_inode']
  with self.assertRaises(ValueError):self.good()
 def test_memory_live_pool_window(self):
  self.d['memory_context'][1]['timestamp_ns']=1
  with self.assertRaises(ValueError):self.good()
 def test_missing_pool_turnover(self):
  for i,r in enumerate(self.d['frames']):r['source_inode']=1000+i
  with self.assertRaises(ValueError):self.good()
if __name__=='__main__':unittest.main()
