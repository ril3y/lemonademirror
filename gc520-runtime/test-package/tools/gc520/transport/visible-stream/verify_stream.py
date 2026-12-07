#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Saved33-frame correctness evidence only; never connect/submit/decode.
No cadence or observer PASS is inferred from these records.
"""
from pathlib import Path
import argparse,hashlib,json
FEATURES=[0xe02c7eca,0xe9399eff,0xfe1fb2db,0xceff0080,0x10000005,0,0x20000,0,0,0,0,0,0]
def validate(d,exit_code,*,allow_test=False):
 def need(ok,label):
  if not ok:raise ValueError('STOP: '+label)
 def eq(obj,key,value):need(type(obj.get(key)) is type(value) and obj[key]==value,key)
 c=json.loads(Path(__file__).with_name('capture-contract.json').read_text())
 need(exit_code==0 and type(exit_code) is int,'external exit');need(allow_test or not d.get('synthetic',False),'synthetic record')
 for k,v in {'case':589826,'state':7,'error':0,'cleanup_error':0,'count':33,'submissions':33,'source_imports':33,'source_releases':33,'commits':33,'presented':33,'producer_pushed':33,'producer_pulled':33,'producer_released':33,'producer_stop_error':0,'registry_mask':31,'outputs':1,'seats':1,'clock_id':1,'peer_pid':8462,'peer_uid':1000,'render_opens':1,'render_close_calls':1,'producer_release_calls':33,'producer_read_start':66,'producer_read_end':66,'producer_readbacks':66,'producer_sync_error':0,'producer_unmap_error':0,'event_clock_error':0}.items():eq(d,k,v)
 for k in ['setup_complete','private_cleanup_called','roles_destroyed','role_removed_acknowledged','restored_sync','buffer_objects_destroyed','producer_finished','producer_eos','observer_required','linear_xrgb']:eq(d,k,True)
 for k in ['panel60_qualified','replacement_presentation_observed']:eq(d,k,False)
 eq(d,'input_sha256',c['input_sha256']);f=d.get('frames',[]);need(len(f)==33,'frame count')
 for i,row in enumerate(f):
  for k,v in {'index':i,'slot':i%2,'generation':i+1,'pts_ns':i*1000000000//60,'stage':9,'fence_status':1,'pixel_match':True,'source_unchanged':True,'source_crc32':c['predictions'][i%32]['source_crc32'],'target_crc32':c['predictions'][i%32]['target_crc32'],'mismatches':0,'guards':0,'kind':15,'presented':1,'discarded':0}.items():eq(row,k,v)
  stamps=['source_ready_ns','submit_ns','fence_ns','owner_read_begin_ns','owner_read_end_ns','compare_end_ns','source_snapshot_end_ns','source_retired_ns','commit_ns','flush_ns']
  need(all(type(row.get(k)) is int and row[k]>0 for k in stamps+['presentation_ns','release_receive_ns','sequence','source_inode']),'frame values')
  need(all(row[a]<=row[b] for a,b in zip(stamps,stamps[1:])),'GPU/source/commit ordering')
  need(type(row.get('source_device')) is int and row['source_device']>=0,'source device')
  need(row['commit_ns']<=row['release_receive_ns'],'release before attachment')
  need(row.get('refresh_ns') in [16666666,16666667],'refresh')
  if i:
   need(row['presentation_ns']>f[i-1]['presentation_ns'] and row['sequence']>f[i-1]['sequence'],'presentation order')
  if i>=2:need(f[i-2]['release_receive_ns']<=row['submit_ns'],'target reused before release')
 slots=d.get('slots',[]);need(len(slots)==2,'slot count');storage=[]
 for i,s in enumerate(slots):
  n=17 if i==0 else 16
  for k,v in {'slot':i,'commits':n,'releases':n,'phase':0,'allocations':1,'mappings':1,'exports':1,'read_start':n,'read_end':n,'model':0x520,'revision':0x5341,'product':0x5202,'customer':0,'eco':0}.items():eq(s,k,v)
  need(type(s.get('core')) is int and 0<=s['core']<4,'core');need(s.get('features')==FEATURES and all(type(x) is int for x in s['features']),'features')
  need(type(s.get('target_inode')) is int and s['target_inode']>0 and type(s.get('target_device')) is int,'target storage');storage.append((s['target_device'],s['target_inode']))
 need(storage[0]!=storage[1],'aliased targets');need(slots[0]['core']==slots[1]['core'],'one GPU')
 identities=[(r['source_device'],r['source_inode']) for r in f];need(all(x not in storage for x in identities),'source/target alias');need(len(set(identities))<33,'producer reuse unobserved')
 memory=d.get('memory_context',[]);need(len(memory)==3,'memory context')
 for i,m in enumerate(memory):
  eq(m,'phase',i);eq(m,'valid',True)
  need(all(type(m.get(k)) is int and m[k]>=0 for k in ['timestamp_ns','CmaTotal_kB','CmaFree_kB','MemAvailable_kB']),'memory fields')
  need(m['timestamp_ns']>0 and m['CmaTotal_kB']>0 and m['CmaFree_kB']<=m['CmaTotal_kB'],'memory bounds')
 need(memory[0]['timestamp_ns']<=f[0]['source_ready_ns'] and f[10]['source_ready_ns']<=memory[1]['timestamp_ns']<=f[10]['submit_ns'],'live-pool context timing')
 need(memory[2]['timestamp_ns']>=max(r['release_receive_ns'] for r in f),'post cleanup context timing')
 return {'saved_stream_correctness':'PASS','frames':33,'targets':2,'unique_source_storage':len(set(identities)),'observer_and_external_parent_health_still_required':True,'panel60_qualified':False,'cadence_evaluated':False}
def main():
 a=argparse.ArgumentParser();a.add_argument('capture',type=Path);a.add_argument('--exit',type=int,required=True);v=a.parse_args()
 try:
  b=v.capture.read_bytes();o=validate(json.loads(b),v.exit);o['capture_sha256']=hashlib.sha256(b).hexdigest();print(json.dumps(o,sort_keys=True))
 except (ValueError,KeyError,TypeError) as e:raise SystemExit(str(e))
if __name__=='__main__':main()
