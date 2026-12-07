#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Validate SAVED output; never connect, decode, allocate, or submit.
Software-restored status always still needs external parent/observer evidence.
"""
import argparse,hashlib,json
from pathlib import Path
FEATURES=[0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0]
INPUT='71ab79bcf6335a5ad6c6a5b2cbc65825c79636419fc3bb30b20a3f260f586ab4'
DECODED='cc6974a34c026fc41b80333a47be8fe119ae24399482f447fff0ca426fec7d6b'
def validate(d,exit_code):
    def need(ok,label):
        if not ok:raise ValueError('STOP: '+label)
    need(type(exit_code) is int and exit_code==0,'external exit')
    need(not d.get('synthetic',False),'synthetic result')
    expected={'registry_mask':31,'outputs':1,'seats':1,'clock_id':1,'case':589825,'state':7,'error':0,'cleanup_error':0,
              'peer_pid':8462,'peer_uid':1000,'render_state':6,'render_stage':15,'render_error':0,'render_cleanup_error':0,
              'submit_attempts':1,'fence_status':1,'source_crc32':2022052628,'target_crc32':1755748580,'bytes_compared':11412992,
              'target_mismatches':0,'target_guard_mismatches':0,'source_imports':1,'target_imports':1,'packet_words':1774,'bands':120,
              'buffer_releases':1,'presented':1,'discarded':0,'sync_outputs':1,'producer_stop_error':0,
              'producer_read_start':2,'producer_read_end':2,'producer_readbacks':2}
    for k,v in expected.items():need(type(d.get(k)) is int and d[k]==v,k)
    for k in ['linear_xrgb','render_attempted','fence_checked','pixel_match','source_unchanged','commit_attempted','buffer_accepted',
              'detach_acknowledged','roles_destroyed','role_removed_acknowledged','restored_sync','hold_complete','producer_released','GPU_cleanup_called','source_release_called',
              'observer_confirmation_required','software_restored_pending_observer']:need(d.get(k) is True,k)
    for k in ['params_failed','framebuffer_control_by_client','service_or_master_control_by_client','panel60_qualified']:need(d.get(k) is False,k)
    need(type(d.get('kind')) is int and d['kind'] in [7,15],'presentation flags')
    need(d.get('zero_copy') is bool(d['kind']&8),'zero-copy consistency')
    need(type(d.get('presentation_timestamp_ns')) is int and d['presentation_timestamp_ns']>0,'timestamp')
    need(type(d.get('sequence')) is int and d['sequence']>=0,'sequence')
    need(type(d.get('refresh_ns')) is int and 16000000<=d['refresh_ns']<=17000000,'refresh')
    g=d.get('commit_geometry',{})
    need(g.get('width')==1920 and g.get('height')==1080 and g.get('scale')==1 and g.get('transform')==1 and
         g.get('config_width') in [0,1080] and g.get('config_height') in [0,1920],'commit geometry')
    p=d.get('profile',{})
    need(type(p.get('core')) is int and 0<=p['core']<4,'selected core')
    need(all(type(p.get(k)) is int and p[k]==v for k,v in [('model',0x520),('revision',0x5341),('product',0x5202),('customer',0),('eco',0)]),'identity')
    need(p.get('features')==FEATURES and all(type(x) is int for x in p['features']),'features')
    need(d.get('producer_input_sha256')==INPUT and d.get('decoded_sha256')==DECODED,'source hash')
    t=d.get('client_receive_timing',{})
    need(t.get('clock_id')==1 and type(t.get('event_clock_error')) is int and t['event_clock_error']==0,'event clock')
    ordered=['presented_event_ns','detach_request_ns','detach_ack_ns','role_request_begin_ns','role_request_end_ns','role_ack_ns','final_sync_ack_ns']
    need(all(type(t.get(k)) is int and t[k]>0 for k in ordered+['release_event_ns']),'receive timestamp fields')
    need(all(t[a]<=t[b] for a,b in zip(ordered,ordered[1:])),'receive timestamp order')
    need(t['detach_request_ns']-t['presented_event_ns']>=8000000000,'observed hold interval')
    need(t['release_event_ns']<=t['final_sync_ack_ns'],'release before final sync')
    need(d.get('replacement_presentation_observed') is False,'replacement observation scope')
    relative='before-role-requests' if t['release_event_ns']<t['role_request_begin_ns'] else 'during-role-processing' if t['release_event_ns']<t['role_ack_ns'] else 'after-role-ack'
    return {'saved_visible_software_validation':'PASS','consumer_path':'non-cursor-plane-zero-copy' if d['zero_copy'] else 'compositor-copy',
            'release_receive_order':relative,'release_receive_minus_role_request_end_ns':t['release_event_ns']-t['role_request_end_ns'],
            'replacement_presentation_observed':False,'last_server_busy_ref_identified':False,'external_parent_health_and_observer_still_required':True,'panel60_qualified':False}
def main():
    a=argparse.ArgumentParser();a.add_argument('capture',type=Path);a.add_argument('--exit',type=int,required=True);v=a.parse_args()
    try:
        b=v.capture.read_bytes();out=validate(json.loads(b),v.exit);out['capture_sha256']=hashlib.sha256(b).hexdigest();print(json.dumps(out,sort_keys=True))
    except (ValueError,KeyError,TypeError) as e:raise SystemExit(str(e))
if __name__=='__main__':main()
