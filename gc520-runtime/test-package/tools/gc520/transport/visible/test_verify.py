# SPDX-License-Identifier: MIT
import copy,unittest
from verify_visible import validate,FEATURES,INPUT,DECODED
class SavedResultTests(unittest.TestCase):
    def setUp(self):
        self.d={k:0 for k in ['error','cleanup_error','render_error','render_cleanup_error','target_mismatches','target_guard_mismatches','discarded','producer_stop_error']}
        self.d.update({k:1 for k in ['outputs','seats','clock_id','submit_attempts','fence_status','source_imports','target_imports','buffer_releases','presented','sync_outputs']})
        self.d.update(registry_mask=31,case=589825,state=7,peer_pid=8462,peer_uid=1000,render_state=6,render_stage=15,
                      source_crc32=2022052628,target_crc32=1755748580,bytes_compared=11412992,packet_words=1774,bands=120,
                      producer_read_start=2,producer_read_end=2,producer_readbacks=2,kind=7,zero_copy=False,
                      presentation_timestamp_ns=1000000000,refresh_ns=16666667,sequence=123,
                      commit_geometry=dict(width=1920,height=1080,scale=1,transform=1,config_width=1080,config_height=1920),
                      profile=dict(core=1,model=0x520,revision=0x5341,product=0x5202,customer=0,eco=0,features=FEATURES),
                      producer_input_sha256=INPUT,decoded_sha256=DECODED,
                      client_receive_timing=dict(clock_id=1,event_clock_error=0,presented_event_ns=1000000000,detach_request_ns=9000000000,
                        detach_ack_ns=9001000000,role_request_begin_ns=9002000000,role_request_end_ns=9003000000,
                        role_ack_ns=9004000000,release_event_ns=9005000000,final_sync_ack_ns=9006000000),replacement_presentation_observed=False)
        for k in ['linear_xrgb','render_attempted','fence_checked','pixel_match','source_unchanged','commit_attempted','buffer_accepted','detach_acknowledged','roles_destroyed','role_removed_acknowledged','restored_sync','hold_complete','producer_released','GPU_cleanup_called','source_release_called','observer_confirmation_required','software_restored_pending_observer']:self.d[k]=True
        for k in ['params_failed','framebuffer_control_by_client','service_or_master_control_by_client','panel60_qualified']:self.d[k]=False
    def test_software_fixture(self):
        self.assertEqual(validate(self.d,0)['consumer_path'],'compositor-copy')
    def test_direct_flag(self):
        self.d.update(kind=15,zero_copy=True);self.assertEqual(validate(self.d,0)['consumer_path'],'non-cursor-plane-zero-copy')
    def test_each_scalar_gate(self):
        for k,v in self.d.items():
            if k in ['kind','sequence','presentation_timestamp_ns','refresh_ns','commit_geometry','profile','client_receive_timing']:continue
            d=copy.deepcopy(self.d);d[k]=(not v) if type(v) is bool else v+1 if type(v) is int else 'wrong'
            with self.subTest(k=k):
                with self.assertRaises(ValueError):validate(d,0)
    def test_synthetic_and_exit(self):
        for code in [1,3,124,137,-15]:
            with self.assertRaises(ValueError):validate(self.d,code)
        self.d['synthetic']=True
        with self.assertRaises(ValueError):validate(self.d,0)
    def test_profile_mutations(self):
        for i in range(13):
            d=copy.deepcopy(self.d);d['profile']['features'][i]^=1
            with self.assertRaises(ValueError):validate(d,0)
        for k in ['model','revision','product','customer','eco']:
            d=copy.deepcopy(self.d);d['profile'][k]+=1
            with self.assertRaises(ValueError):validate(d,0)
    def test_output(self):
        for k in ['width','height','scale','transform','config_width','config_height']:
            d=copy.deepcopy(self.d);d['commit_geometry'][k]+=1
            with self.assertRaises(ValueError):validate(d,0)
    def test_flags(self):
        for kind in [0,1,3,8,9,11,23]:
            self.d['kind']=kind
            with self.assertRaises(ValueError):validate(self.d,0)
    def test_trace_clock_and_fields(self):
        for key in self.d['client_receive_timing']:
            d=copy.deepcopy(self.d);d['client_receive_timing'][key]=0 if key not in ['clock_id','event_clock_error'] else 2
            with self.subTest(key=key):
                with self.assertRaises(ValueError):validate(d,0)
    def test_trace_order_and_release_scope(self):
        d=copy.deepcopy(self.d);d['client_receive_timing']['role_ack_ns']=1
        with self.assertRaises(ValueError):validate(d,0)
        self.d['client_receive_timing']['release_event_ns']=2000000000
        self.assertEqual(validate(self.d,0)['release_receive_order'],'before-role-requests')
        self.d['client_receive_timing']['release_event_ns']=9003500000
        self.assertEqual(validate(self.d,0)['release_receive_order'],'during-role-processing')
        self.d['client_receive_timing']['release_event_ns']=9007000000
        with self.assertRaises(ValueError):validate(self.d,0)
if __name__=='__main__':unittest.main()
