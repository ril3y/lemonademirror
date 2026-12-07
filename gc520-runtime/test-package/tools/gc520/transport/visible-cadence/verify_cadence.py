#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Saved evidence ONLY. Actual kernel/owner/observer qualification is external."""
from pathlib import Path
import argparse,hashlib,json,statistics
FEATURES=[0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0]
def validate(d,exit_code,*,allow_test=False):
 def need(ok,label):
  if not ok:raise ValueError('STOP: '+label)
 def eq(obj,key,value):need(type(obj.get(key)) is type(value) and obj[key]==value,key)
 c=json.loads(Path(__file__).with_name('capture-contract.json').read_text())
 need(type(exit_code) is int and exit_code==0,'external exit');need(allow_test or not d.get('synthetic',False),'synthetic evidence')
 for k,v in dict(case=589827,state=7,error=0,cleanup_error=0,count=333,submissions=333,source_imports=333,source_releases=333,commits=333,presented=333,producer_pushed=333,producer_pulled=333,producer_released=333,producer_release_calls=333,producer_stop_error=0,registry_mask=31,outputs=1,seats=1,clock_id=1,peer_pid=8462,peer_uid=1000,render_opens=1,render_close_calls=1,producer_read_start=4,producer_read_end=4,producer_readbacks=4,producer_sync_error=0,producer_unmap_error=0,event_clock_error=0,measured_first=32,measured_count=300,repaint_window_assumed_ns=7000000).items():eq(d,k,v)
 for k in ['setup_complete','private_cleanup_called','roles_destroyed','role_removed_acknowledged','restored_sync','buffer_objects_destroyed','producer_finished','producer_eos','observer_required','linear_xrgb']:eq(d,k,True)
 for k in ['panel60_qualified','replacement_presentation_observed','advisory_deadline_is_server_processing_proof']:eq(d,k,False)
 eq(d,'input_sha256',c['input_sha256']);frames=d.get('frames',[]);need(len(frames)==333,'frame count')
 for i,f in enumerate(frames):
  diag=i in [0,332]
  for k,v in dict(index=i,slot=i%2,generation=i+1,pts_ns=i*1000000000//60,stage=9,diagnostic=diag,fence_status=1,pixel_match=diag,source_unchanged=diag,source_crc32=c['predictions'][i%32]['source_crc32'] if diag else 0,target_crc32=c['predictions'][i%32]['target_crc32'] if diag else 0,mismatches=0,guards=0,kind=15,presented=1,discarded=0).items():eq(f,k,v)
  need(type(f.get('acquire_attempts')) is int and 0<f['acquire_attempts']<=0xffffffff,'acquire attempts')
  stamps=['acquire_begin_ns','source_ready_ns','submit_ns','fence_ns']
  diagnostic_clocks=['owner_read_begin_ns','owner_read_end_ns','compare_end_ns','source_snapshot_end_ns']
  if diag:stamps+=diagnostic_clocks
  else:
   for k in diagnostic_clocks:eq(f,k,0)
  stamps+=['source_retired_ns','commit_ns','flush_ns']
  need(all(type(f.get(k)) is int and f[k]>0 for k in stamps+['presentation_ns','presentation_receive_ns','sequence','release_receive_ns','source_inode']),'frame times/identity')
  need(all(f[a]<=f[b] for a,b in zip(stamps,stamps[1:])),'frame timing order')
  need(type(f.get('source_device')) is int and f['source_device']>=0,'source device')
  need(f['commit_ns']<=f['release_receive_ns'],'release before attachment')
  need(f['commit_ns']<=f['presentation_ns']<=f['presentation_receive_ns'],'presentation/client-clock order')
  need(f.get('refresh_ns') in [16666666,16666667],'refresh')
  if i:
   prev=frames[i-1];need(f['presentation_ns']>prev['presentation_ns'] and f['sequence']>prev['sequence'],'presentation order')
   deadline=prev['presentation_ns']+prev['refresh_ns']-7000000
   for k,v in dict(advisory_deadline_ns=deadline,enqueue_margin_ns=deadline-f['commit_ns'],flush_margin_ns=deadline-f['flush_ns']).items():eq(f,k,v)
  else:
   for k in ['advisory_deadline_ns','enqueue_margin_ns','flush_margin_ns']:eq(f,k,0)
  if i>=2:
   eq(f,'reused_release_receive_ns',frames[i-2]['release_receive_ns'])
   need(frames[i-2]['release_receive_ns']<=f['submit_ns'],'reuse before actual release')
  else:eq(f,'reused_release_receive_ns',0)
 slots=d.get('slots',[]);need(len(slots)==2,'slots');storage=[]
 for i,s in enumerate(slots):
  count=167 if i==0 else 166;reads=2 if i==0 else 0
  for k,v in dict(slot=i,commits=count,releases=count,phase=0,allocations=1,mappings=1,exports=1,read_start=reads,read_end=reads,model=0x520,revision=0x5341,product=0x5202,customer=0,eco=0).items():eq(s,k,v)
  need(type(s.get('core')) is int and 0<=s['core']<4,'core');need(s.get('features')==FEATURES and all(type(x) is int for x in s['features']),'features')
  need(type(s.get('target_inode')) is int and s['target_inode']>0 and type(s.get('target_device')) is int,'target identity');storage.append((s['target_device'],s['target_inode']))
 need(storage[0]!=storage[1] and slots[0]['core']==slots[1]['core'],'one GPU/distinct targets')
 source=[(f['source_device'],f['source_inode']) for f in frames];need(all(s not in storage for s in source),'source target alias');need(len(set(source))<333,'pool reuse not observed')
 memory=d.get('memory_context',[]);need(len(memory)==3,'memory context')
 for i,m in enumerate(memory):
  eq(m,'phase',i);eq(m,'valid',True)
  need(all(type(m.get(k)) is int and m[k]>=0 for k in ['timestamp_ns','CmaTotal_kB','CmaFree_kB','MemAvailable_kB']),'memory fields')
  need(m['timestamp_ns']>0 and 0<m['CmaTotal_kB']>=m['CmaFree_kB'],'memory limits')
 need(memory[0]['timestamp_ns']<=frames[0]['acquire_begin_ns'],'baseline time')
 need(frames[10]['source_ready_ns']<=memory[1]['timestamp_ns']<=frames[10]['submit_ns'],'pool context time')
 need(memory[2]['timestamp_ns']>=max(max(f['release_receive_ns'],f['presentation_receive_ns']) for f in frames),'postcleanup time')
 # EXACT300 measured presentations /299 intervals. Final diagnostic excluded.
 measured=frames[32:332];intervals=[]
 for a,b in zip(measured,measured[1:]):
  need(b['sequence']==a['sequence']+1,'missed/repeated measured vblank')
  dt=b['presentation_ns']-a['presentation_ns'];need(9*1000000000<=dt*600<=11*1000000000,'individual measured interval')
  intervals.append(dt)
 total=measured[-1]['presentation_ns']-measured[0]['presentation_ns']
 need(99*299*1000000000<=100*60*total<=101*299*1000000000,'mean measured cadence')
 return dict(saved_cadence_criterion='PASS',measured_presentations=300,measured_intervals=len(intervals),presented_rate_hz=299*1000000000/total,interval_mean_ms=statistics.mean(intervals)/1e6,interval_min_ms=min(intervals)/1e6,interval_max_ms=max(intervals)/1e6,measured_negative_advisory_enqueue_margins=sum(f['enqueue_margin_ns']<0 for f in measured),unique_source_storage=len(set(source)),measured_pixels='unchecked; full endpoints0/332 only',kernel_owner_observer_external_gate='REQUIRED; checker cannot certify',panel60_qualified=False,overlays_qualified=False)
def main():
 a=argparse.ArgumentParser();a.add_argument('capture',type=Path);a.add_argument('--exit',type=int,required=True);v=a.parse_args()
 try:
  b=v.capture.read_bytes();result=validate(json.loads(b),v.exit);result['capture_sha256']=hashlib.sha256(b).hexdigest();print(json.dumps(result,sort_keys=True))
 except (ValueError,KeyError,TypeError,IndexError) as e:raise SystemExit(str(e))
if __name__=='__main__':main()
