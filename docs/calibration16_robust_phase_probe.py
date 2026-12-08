"""Host-only robust-regression sensitivity probe; no firmware or hardware operations."""
import json,math,statistics,struct
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent;RD=ROOT/'docs/calibration16_records';WORK=RD/'diagnosis_after_C111'
def solve(A,y):
 n=len(y);M=[r[:]+[v] for r,v in zip(A,y)]
 for j in range(n):
  p=max(range(j,n),key=lambda k:abs(M[k][j]));assert abs(M[p][j])>1e-9;M[j],M[p]=M[p],M[j]
  for k in range(j+1,n):
   t=M[k][j]/M[j][j]
   for z in range(j,n+1):M[k][z]-=t*M[j][z]
 c=[0.]*n
 for j in range(n-1,-1,-1):c[j]=(M[j][-1]-sum(M[j][k]*c[k] for k in range(j+1,n)))/M[j][j]
 return c
def probe(values,f,orders,k=None):
 X=[]
 for i in range(len(values)):
  row=[1.]
  for h in orders:t=math.tau*f*h*i/2000000;row.extend((math.cos(t),math.sin(t)))
  X.append(row)
 weights=[1.]*len(values);dim=len(X[0])
 for iteration in range(1 if k is None else 7):
  A=[[0.]*dim for _ in range(dim)];b=[0.]*dim
  for row,y,w in zip(X,values,weights):
   for j in range(dim):
    b[j]+=w*y*row[j]
    for z in range(j,dim):A[j][z]+=w*row[j]*row[z]
  for j in range(dim):
   for z in range(j):A[j][z]=A[z][j]
  c=solve(A,b);res=[v-sum(a*b for a,b in zip(row,c)) for row,v in zip(X,values)]
  median=statistics.median(res);sigma=1.4826*statistics.median(abs(v-median) for v in res);sigma=max(sigma,.25)
  if k is not None:weights=[min(1,k*sigma/max(abs(v),1e-12)) for v in res]
 phases=[math.degrees(math.atan2(c[j*2+1],c[j*2+2])) for j in range(len(orders))]
 return dict(components=[dict(order=h,amplitude_peak_mv=math.hypot(c[j*2+1],c[j*2+2]),relative_phase_deg=math.remainder(phases[j]-h*phases[0],360)) for j,h in enumerate(orders)],residual_rms_mv=math.sqrt(statistics.mean(v*v for v in res)),residual_mad_sigma_mv=sigma,weighted_sample_fraction=sum(w<.999 for w in weights)/len(weights),mean_weight=statistics.mean(weights),iterations=iteration+1)
def arc(values):
 a=sorted(v%360 for v in values);g=[a[i+1]-a[i] for i in range(len(a)-1)]+[a[0]+360-a[-1]];return 360-max(g)
out=[]
for folder,orders,label in [('diagnosis_after_C111',[1,2],'current_user_confirmed_C111'),('diagnosis_after_C075',[1,2,5,9,16],'prior_diagnostic_only_source_truth_not_reestablished')]:
 w=RD/folder;receiptfile=next(w.glob('adc_snapshot_20261206_180605_*/receipt.json')) if folder.endswith('C111') else w/'adc_snapshot_20261205_222518_598075/receipt.json'
 receipt=json.loads(receiptfile.read_text(encoding='utf-8-sig'));replay=json.loads((w/('raw_frame_replay_results_C111.json' if folder.endswith('C111') else 'raw_frame_replay_results.json')).read_text(encoding='utf-8-sig'))
 records=[]
 for meta in receipt['frames']:
  vals=struct.unpack('<4096f',Path(meta['binary_path']).read_bytes());host=next(x for x in replay['results'] if x['frame_index']==meta['frame_index'] and x['centered']==0);freq=host['raw_fundamental_hz']
  results={name:probe(vals,freq,orders,k) for name,k in [('ordinary_LS',None),('Huber1_5',1.5),('Huber2_5',2.5)]}
  for j,h in enumerate(orders):
   original=next(x for x in host['components'] if x['order']==h)
   assert abs(results['ordinary_LS']['components'][j]['amplitude_peak_mv']-original['double_reference_peak_mv'])<1e-7
   assert abs(math.remainder(results['ordinary_LS']['components'][j]['relative_phase_deg']-original['double_reference_relative_phase_deg'],360))<1e-7
  records.append(dict(frame_index=meta['frame_index'],frequency_hz=freq,results=results))
 spans={name:{'H'+str(h):arc([r['results'][name]['components'][j]['relative_phase_deg'] for r in records]) for j,h in enumerate(orders)} for name in records[0]['results']}
 out.append(dict(data_role=label,receipt=str(receiptfile),records=records,three_frame_phase_covering_arc_deg=spans))
p=WORK/'robust_regression_sensitivity.json';assert not p.exists()
p.write_text(json.dumps(dict(scope='Host-only method sensitivity on3current and3historical diagnostic frames. Not independent accuracy or firmware acceptance. Different numerical answer/less3-frame spread does not establish lower true error. No records discarded; Huber weights affect samples and require renewed calibration/target validation if implemented.',datasets=out),ensure_ascii=False,indent=2,allow_nan=False)+'\n',encoding='utf-8',newline='\n')
for d in out:print(json.dumps(dict(role=d['data_role'],spans=d['three_frame_phase_covering_arc_deg'],MAD_sigma_ranges={name:[min(r['results'][name]['residual_mad_sigma_mv'] for r in d['records']),max(r['results'][name]['residual_mad_sigma_mv'] for r in d['records'])] for name in d['records'][0]['results']}),ensure_ascii=False))
