import csv,json,math,statistics,hashlib,cmath,re,sys
from pathlib import Path
from datetime import datetime,timezone,timedelta
ROOT=Path(r'D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting')
RD=ROOT/'docs'/'calibration16_records'
wrap=lambda x:(x+180)%360-180
def cm(v):
    z=sum((cmath.exp(1j*math.radians(x)) for x in v),0j)/len(v)
    return math.degrees(cmath.phase(z))%360
def metric(v,limit):
    return {'count':len(v),'mean_signed_error':statistics.mean(v),'rmse':math.sqrt(statistics.mean([x*x for x in v])),'maximum_absolute_error':max(map(abs,v)),'p95_absolute_error':sorted(map(abs,v))[min(len(v)-1,math.ceil(.95*len(v))-1)],'pass_count':sum(abs(x)<=limit for x in v),'limit':limit}
configs=[]; excluded=[]; repeats=[]; manifests=[]
all_summaries=sorted(RD.glob('*_summary.json'))
for path in all_summaries:
    s=json.loads(path.read_text(encoding='utf-8-sig'))
    if 'point_id' not in s: continue
    pid=s['point_id']; eligible=s.get('eligible_for_main_calibration_fit') is True
    match=re.match(r'C(\d+)',pid)
    if match and int(match.group(1))>70:
        excluded.append({'point_id':pid,'summary':str(path),'reason':'Outside the fixed C070 analysis cutoff.'})
        continue
    if not eligible:
        excluded.append({'point_id':pid,'summary':str(path),'reason':s.get('fit_exclusion_reason',s.get('reference_status')),'role':s.get('dataset_role')})
        continue
    ref=s.get('confirmed_reference',{}); comps=ref.get('components',[])
    assert 'confirmed' in s.get('reference_status','').lower() and 2<=len(comps)<=5,(pid,'reference')
    assert ref['measurement_mode']==1
    cp=Path(s['csv_path'])
    assert hashlib.sha256(cp.read_bytes()).hexdigest()==s['csv_sha256'],(pid,'hash')
    with cp.open(encoding='utf-8-sig',newline='') as f:
        dr=csv.DictReader(f); raw=list(dr); assert len(dr.fieldnames)==76
    values=[]
    for idx,row in enumerate(raw,1):
        n={k:float(v) for k,v in row.items() if k!='record_type'}
        if n['valid']!=1 or n['saturated_count']!=0 or n['adc_error_code']!=0: continue
        assert row['record_type']=='CAL' and n['schema_version']==2 and n['mode']==1
        assert n['input_load_factor']==n['voltage_scale']==1
        assert n['component_count']==len(comps)
        assert [n[f'row{i}_harmonic_order'] for i in range(len(comps))]==[c['order'] for c in comps],pid
        assert all(n[k]==0 for i in range(len(comps),5) for k in n if k.startswith(f'row{i}_'))
        assert abs(n['fundamental_raw_hz']-ref['fundamental_hz'])<ref['fundamental_hz']*.005
        values.append((idx,n))
    assert len(values)==s['records']==32,pid
    indices=[i for i,_ in values]
    if 'analysis_data_record_indices_1_based' in s: assert indices==s['analysis_data_record_indices_1_based']
    signature=tuple((c['order'],c['frequency_hz'],c['amplitude_mVpp'],c['relative_phase_deg']%360) for c in comps)
    cg=[]
    for i,c in enumerate(comps):
        av=[n[f'row{i}_amplitude_raw_peak_mv'] for _,n in values]
        err=[wrap(n[f'row{i}_relative_phase_raw_deg']-c['relative_phase_deg']) for _,n in values]
        assert max(map(abs,err))<90,(pid,'unwrap range')
        cg.append({'h':c['order'],'f':c['frequency_hz'],'f1':ref['fundamental_hz'],'target_amplitude':c['amplitude_peak_mv'],'phase_reference':c['relative_phase_deg']%360,'raw_amplitudes':av,'raw_phase_errors':err,'phase_mean_error':wrap(cm(err)),'current_amplitude_errors':[n[f'row{i}_amplitude_frame_peak_mv']-c['amplitude_peak_mv'] for _,n in values],'current_phase_errors':[wrap(n[f'row{i}_relative_phase_calibrated_deg']-c['relative_phase_deg']) for _,n in values]})
    conf={'point_id':pid,'summary_path':str(path),'summary_sha256_before_fit':hashlib.sha256(path.read_bytes()).hexdigest(),'csv_path':str(cp),'csv_sha256':s['csv_sha256'],'source_signature':signature,'reference':ref,'groups':cg,'rows':[n for _,n in values],'indices':indices,'raw_records':len(raw)}
    if pid.startswith('C009R2_'):
        repeats.append(conf)
        excluded.append({'point_id':pid,'summary':str(path),'reason':'Same physical source configuration as C009; reserved as same-configuration repeat check to avoid double training weight.','role':'repeatability_only_for_this_initial_amplitude_phase_fit'})
    else: configs.append(conf)
assert len(configs)==64 and sum(len(c['rows']) for c in configs)==2048
assert len({tuple(c['source_signature']) for c in configs})==len(configs),'physical duplicates'
assert all(not c['point_id'].startswith(('A','C001_','C002_','C027_','C038_','C049_','C060_','C009R_')) for c in configs)
# An incomplete C017 capture has no completed summary and is explicitly excluded.
for p in RD.glob('C017_CONV_H1_H5_PHASE0_20*.csv'):
    excluded.append({'point_id':'C017_CONV_H1_H5_PHASE0','csv_path':str(p),'reason':'Incomplete original capture; official data are C017R.','role':'incomplete_diagnostic'})

def amp_basis(name,f,a):
    x=f/500000.
    if name=='constant_gain': return [1.]
    if name=='frequency_cubic': return [1.,x,x*x,x*x*x]
    w=1-min(1.,max(0.,a/50.))
    return [1.,x,x*x,x*x*x,x*w,x*x*w]
def phase_basis(name,h,f,f1):
    x=f/500000.; b=f1/500000.
    powers=[0,2,3] if name=='coupled_cubic' else ([2,3,4] if name=='zero_intercept_quartic' else [0,2,3,4])
    return [(1-h) if p==0 else x**p-h*b**p for p in powers]
# Reorthogonalized modified Gram-Schmidt QR, column-scaled for stable small least squares.
def solve(X,y):
    m=len(X); n=len(X[0]); columns=[[X[i][j] for i in range(m)] for j in range(n)]
    scales=[math.sqrt(math.fsum(x*x for x in col)) for col in columns]
    assert all(x>1e-12 for x in scales)
    columns=[[x/scales[j] for x in col] for j,col in enumerate(columns)]
    Q=[]; R=[[0.]*n for _ in range(n)]
    for j,col in enumerate(columns):
        v=col[:]
        for _ in range(2):
            for k,q in enumerate(Q):
                dot=math.fsum(a*b for a,b in zip(q,v)); R[k][j]+=dot
                v=[a-dot*b for a,b in zip(v,q)]
        length=math.sqrt(math.fsum(a*a for a in v)); assert length>1e-10
        R[j][j]=length; Q.append([a/length for a in v])
    z=[math.fsum(a*b for a,b in zip(q,y)) for q in Q]
    answer=[0.]*n
    for j in range(n-1,-1,-1):
        answer[j]=(z[j]-math.fsum(R[j][k]*answer[k] for k in range(j+1,n)))/R[j][j]
    return [answer[j]/scales[j] for j in range(n)]
def fit(part,kind,name):
    X=[]; y=[]
    for conf in part:
        groups=conf['groups'] if kind=='amplitude' else conf['groups'][1:]
        weight=1/math.sqrt(len(groups))
        for g in groups:
            if kind=='amplitude':
                aa=g['raw_amplitudes']; features=[amp_basis(name,g['f'],a) for a in aa]
                row=[statistics.mean([a*b[j] for a,b in zip(aa,features)]) for j in range(len(features[0]))]
                target=g['target_amplitude']-statistics.mean(aa)
            else:
                row=phase_basis(name,g['h'],g['f'],g['f1']); target=g['phase_mean_error']
            X.append([weight*v for v in row]); y.append(weight*target)
    return solve(X,y)
def predict_amp(name,coef,g,a):
    gain=1+math.fsum(c*v for c,v in zip(coef,amp_basis(name,g['f'],a)))
    return a*gain
def phase_offset(name,coef,g):
    return math.fsum(c*v for c,v in zip(coef,phase_basis(name,g['h'],g['f'],g['f1'])))
def evaluate(conf,kind,name,coef):
    result=[]
    for g in conf['groups']:
        if kind=='amplitude': result.extend(predict_amp(name,coef,g,a)-g['target_amplitude'] for a in g['raw_amplitudes'])
        elif g['h']>1:
            off=phase_offset(name,coef,g); result.extend(wrap(v-off) for v in g['raw_phase_errors'])
    return result
models={}
for kind,names,limit in [('amplitude',['constant_gain','frequency_cubic','existing_six_parameter'],1),('phase',['coupled_cubic','coupled_quartic','zero_intercept_quartic'],1)]:
    models[kind]={}
    for name in names:
        coef=fit(configs,kind,name)
        training=[v for conf in configs for v in evaluate(conf,kind,name,coef)]
        per_config_cv={}; cvcoef={}
        for index,conf in enumerate(configs):
            cc=fit(configs[:index]+configs[index+1:],kind,name)
            per_config_cv[conf['point_id']]=metric(evaluate(conf,kind,name,cc),limit)
            cvcoef[conf['point_id']]=cc
        cv_values=[v for conf in configs for v in evaluate(conf,kind,name,cvcoef[conf['point_id']])]
        by_base={}
        for frequency in sorted({conf['reference']['fundamental_hz'] for conf in configs}):
            train=[conf for conf in configs if conf['reference']['fundamental_hz']!=frequency]
            val=[conf for conf in configs if conf['reference']['fundamental_hz']==frequency]
            cc=fit(train,kind,name)
            errs=[v for conf in val for v in evaluate(conf,kind,name,cc)]
            by_base[str(frequency)]=metric(errs,limit)
        models[kind][name]={'coefficients':coef,'training':metric(training,limit),'leave_one_configuration_out':metric(cv_values,limit),'leave_one_configuration_out_per_config':per_config_cv,'leave_one_configuration_out_coefficients':cvcoef,'leave_one_base_frequency_out':by_base}
for kind,candidates in models.items():
    for name,model in candidates.items():
        model['configuration_equalized_loco_rmse']=math.sqrt(statistics.mean(v['rmse']**2 for v in model['leave_one_configuration_out_per_config'].values()))
        model['configuration_equalized_training_rmse']=math.sqrt(statistics.mean(metric(evaluate(c,kind,name,model['coefficients']),1)['rmse']**2 for c in configs))
selection={kind:min(candidates,key=lambda name:candidates[name]['configuration_equalized_loco_rmse']) for kind,candidates in models.items()}
# Current firmware and raw baselines on exactly the same eligible configurations.
baselines={}
for kind in ('amplitude','phase'):
    current=[]; raw=[]
    for conf in configs:
        for g in conf['groups']:
            if kind=='amplitude':
                current.extend(g['current_amplitude_errors']); raw.extend(a-g['target_amplitude'] for a in g['raw_amplitudes'])
            elif g['h']>1:
                current.extend(g['current_phase_errors']); raw.extend(g['raw_phase_errors'])
    baselines[kind]={'raw':metric(raw,1),'current_calibrated':metric(current,1)}
intrinsic=[]; correlation=[]
for conf in configs:
    for g in conf['groups'][1:]:
        values=sorted(v%360 for v in g['raw_phase_errors'])
        gaps=[b-a for a,b in zip(values,values[1:])]+[values[0]+360-values[-1]]
        half=(360-max(gaps))/2
        intrinsic.append({'point_id':conf['point_id'],'harmonic_order':g['h'],'frequency_hz':g['f'],'base_frequency_hz':g['f1'],'source_peak_amplitude_mv':g['target_amplitude'],'best_constant_offset_max_error_lower_bound_deg':half,'constant_correction_cannot_meet_1deg':half>1})
    high=conf['groups'][1:]
    if len(high)>=2:
        centered=[[e-statistics.mean(g['raw_phase_errors']) for e in g['raw_phase_errors']] for g in high]
        common=[statistics.mean([v[i]/g['h'] for g,v in zip(high,centered)]) for i in range(32)]
        energy=math.fsum(e*e for v in centered for e in v)
        residual=math.fsum((v[i]-g['h']*common[i])**2 for g,v in zip(high,centered) for i in range(32))
        pairs=[]
        for i in range(len(centered)):
            for j in range(i+1,len(centered)):
                a,b=centered[i],centered[j]
                den=math.sqrt(math.fsum(v*v for v in a)*math.fsum(v*v for v in b))
                pairs.append(math.fsum(x*y for x,y in zip(a,b))/den if den else 0.)
        correlation.append({'point_id':conf['point_id'],'base_frequency_hz':conf['reference']['fundamental_hz'],'harmonic_order_scaled_common_mode_explained_fraction':1-residual/energy if energy else 0.,'minimum_pairwise_correlation':min(pairs),'median_pairwise_correlation':statistics.median(pairs),'fundamental_equivalent_common_jitter_std_deg':statistics.pstdev(common),'interpretation':'Diagnostic consistency with shared fundamental phase estimation noise; not proof of hardware cause and not a deployable reference-free correction.'})
preview={'selected':selection,'models':{kind:{name:{k:v for k,v in model.items() if k in ('coefficients','training','leave_one_configuration_out','leave_one_base_frequency_out')} for name,model in candidates.items()} for kind,candidates in models.items()},'baselines':baselines,'training_configurations':len(configs),'training_frames':sum(len(c['rows']) for c in configs),'constant_offset_failure_count':sum(v['constant_correction_cannot_meet_1deg'] for v in intrinsic),'total_harmonic_batches':len(intrinsic),'worst_constant_offset_lower_bounds':sorted(intrinsic,key=lambda v:v['best_constant_offset_max_error_lower_bound_deg'],reverse=True)[:5],'correlation_by_base':{str(f):{'median_explained_fraction':statistics.median(x['harmonic_order_scaled_common_mode_explained_fraction'] for x in correlation if x['base_frequency_hz']==f),'median_pairwise_correlation':statistics.median(x['median_pairwise_correlation'] for x in correlation if x['base_frequency_hz']==f)} for f in sorted({x['base_frequency_hz'] for x in correlation})}}


if '--write-results' not in sys.argv:
    print(json.dumps({'mode':'read_only_reproduction','fixed_cutoff':'C070','source_configurations':len(configs),'frames':sum(len(c['rows']) for c in configs),'selection':selection,'selected_model_results':{kind:models[kind][name] for kind,name in selection.items()}},ensure_ascii=False,indent=2))
    raise SystemExit(0)

# Model selection uses equal source-configuration weight. The same folds also tune
# the model, so these diagnostics do not replace an independent post-freeze test.
am=selection['amplitude']; pm=selection['phase']
ac=models['amplitude'][am]['coefficients']; pc=models['phase'][pm]['coefficients']
stamp=datetime.now(timezone(timedelta(hours=8))).strftime('%Y%m%d_%H%M%S_%f')
prefix='amplitude_phase_fit_initial_'+stamp
json_path=RD/(prefix+'.json'); report_path=RD/(prefix+'_report.md')
component_path=RD/(prefix+'_component_residuals.csv')
totals_path=RD/(prefix+'_frame_totals.csv')
script_path=ROOT/'docs'/'calibration16_fit_initial_after_C070.py'
next_id='C071_CONV_H1_H14_H15_H16_F10K_H1_180_PHASE180'
next_plan_path=RD/(next_id+'_reference_plan.json')
assert not any(p.exists() for p in (json_path,report_path,component_path,totals_path,next_plan_path))
# Total-Vpp estimates are accompanied by a rigorous uniform-grid second-derivative
# bound, so root bracketing need not assume every closely spaced extremum is found.
N=2048
all_orders=sorted({g['h'] for conf in configs for g in conf['groups']})
S={h:[math.sin(h*math.tau*k/N) for k in range(N)] for h in all_orders}
C={h:[math.cos(h*math.tau*k/N) for k in range(N)] for h in all_orders}
def extrema_bounds(harmonics,amplitudes,angles,intervals=N):
    terms=[(h,a,math.radians(angle)) for h,a,angle in zip(harmonics,amplitudes,angles)]
    if intervals==N:
        ss=[a*math.cos(p) for h,a,p in terms]; cc=[a*math.sin(p) for h,a,p in terms]
        ys=[math.fsum(b*S[h][k]+d*C[h][k] for h,b,d in zip(harmonics,ss,cc)) for k in range(N)]
        ds=[math.fsum(h*(b*C[h][k]-d*S[h][k]) for h,b,d in zip(harmonics,ss,cc)) for k in range(N)]
    else:
        ys=[math.fsum(a*math.sin(h*math.tau*k/intervals+p) for h,a,p in terms) for k in range(intervals)]
        ds=[math.fsum(h*a*math.cos(h*math.tau*k/intervals+p) for h,a,p in terms) for k in range(intervals)]
    def w(t): return math.fsum(a*math.sin(h*t+p) for h,a,p in terms)
    def d(t): return math.fsum(h*a*math.cos(h*t+p) for h,a,p in terms)
    candidates=[min(ys),max(ys)]
    for k in range(intervals):
        lo=math.tau*k/intervals; hi=math.tau*(k+1)/intervals
        fl=ds[k]; fr=ds[(k+1)%intervals]
        if abs(fl)<1e-12: candidates.append(ys[k])
        if fl*fr<0:
            for _ in range(32):
                mid=(lo+hi)/2; fm=d(mid)
                if fl*fm<=0: hi=mid
                else: lo=mid; fl=fm
            candidates.append(w((lo+hi)/2))
    lower=max(candidates)-min(candidates)
    grid_vpp=max(ys)-min(ys)
    bound=math.fsum(abs(a)*h*h for h,a,p in terms)*(math.tau/intervals)**2/4
    upper=grid_vpp+bound+1e-9
    assert lower<=upper+1e-8
    return lower,max(upper,lower),bound
component_rows=[]; totals_rows=[]; configuration_results=[]
buckets={axis:{} for axis in ('harmonic_order','component_frequency_hz','base_frequency_hz','source_component_peak_mv','source_relative_phase_deg','component_count')}
def add_bucket(axis,key,amp_train,amp_cv,phase_train,phase_cv):
    obj=buckets[axis].setdefault(str(key),{'amplitude_training':[],'amplitude_loco':[],'phase_training':[],'phase_loco':[]})
    for name,vals in [('amplitude_training',amp_train),('amplitude_loco',amp_cv),('phase_training',phase_train),('phase_loco',phase_cv)]: obj[name].extend(vals)
for conf in configs:
    pid=conf['point_id']; groups=conf['groups']
    avc=models['amplitude'][am]['leave_one_configuration_out_coefficients'][pid]
    pvc=models['phase'][pm]['leave_one_configuration_out_coefficients'][pid]
    group_results=[]
    train_A=[]; cv_A=[]; train_P=[]; cv_P=[]
    for g in groups:
        off=0. if g['h']==1 else phase_offset(pm,pc,g)
        offcv=0. if g['h']==1 else phase_offset(pm,pvc,g)
        aa=[predict_amp(am,ac,g,a) for a in g['raw_amplitudes']]
        ca=[predict_amp(am,avc,g,a) for a in g['raw_amplitudes']]
        pp=[wrap(e-off) for e in g['raw_phase_errors']]
        cp=[wrap(e-offcv) for e in g['raw_phase_errors']]
        ae=[a-g['target_amplitude'] for a in aa]; ce=[a-g['target_amplitude'] for a in ca]
        train_A.append(aa); cv_A.append(ca)
        train_P.append([(g['phase_reference']+p)%360 for p in pp])
        cv_P.append([(g['phase_reference']+p)%360 for p in cp])
        group_results.append({'harmonic_order':g['h'],'frequency_hz':g['f'],'source_peak_mv':g['target_amplitude'],'source_phase_deg':g['phase_reference'],'amplitude_training':metric(ae,1),'amplitude_loco':metric(ce,1),'phase_training':metric(pp,1) if g['h']>1 else None,'phase_loco':metric(cp,1) if g['h']>1 else None,'phase_system_offset_deg':off,'phase_loco_offset_deg':offcv})
        for i,idx in enumerate(conf['indices']):
            component_rows.append({'point_id':pid,'data_record_index_1_based':idx,'harmonic_order':g['h'],'frequency_hz':g['f'],'base_frequency_hz':g['f1'],'source_peak_mv':g['target_amplitude'],'source_relative_phase_deg':g['phase_reference'],'raw_peak_mv':g['raw_amplitudes'][i],'current_amplitude_error_mv':g['current_amplitude_errors'][i],'training_peak_mv':aa[i],'training_amplitude_error_mv':ae[i],'loco_peak_mv':ca[i],'loco_amplitude_error_mv':ce[i],'raw_relative_phase_deg':(g['phase_reference']+g['raw_phase_errors'][i])%360,'current_phase_error_deg':g['current_phase_errors'][i],'training_relative_phase_deg':train_P[-1][i],'training_phase_error_deg':pp[i],'loco_relative_phase_deg':cv_P[-1][i],'loco_phase_error_deg':cp[i]})
        pv,cv=(pp,cp) if g['h']>1 else ([],[])
        for axis,key in [('harmonic_order',g['h']),('component_frequency_hz',g['f']),('base_frequency_hz',g['f1']),('source_component_peak_mv',g['target_amplitude']),('source_relative_phase_deg',g['phase_reference']),('component_count',len(groups))]:
            add_bucket(axis,key,ae,ce,pv,cv)
    for i,idx in enumerate(conf['indices']):
        row={'point_id':pid,'data_record_index_1_based':idx,'reference_vpp_mv':conf['reference']['expected_input_vpp_mv'],'reference_ac_rms_mv':conf['reference']['expected_input_ac_rms_mv']}
        hs=[g['h'] for g in groups]
        for label,As,Ps in [('training',train_A,train_P),('loco',cv_A,cv_P)]:
            a=[v[i] for v in As]; p=[v[i] for v in Ps]
            low,high,bound=extrema_bounds(hs,a,p)
            rms=math.sqrt(math.fsum(v*v for v in a)/2)
            errlo=low-row['reference_vpp_mv']; errhi=high-row['reference_vpp_mv']
            maxerr=max(abs(errlo),abs(errhi))
            row.update({label+'_vpp_estimate_mv':low,label+'_vpp_upper_bound_mv':high,label+'_vpp_error_mv':errlo,label+'_vpp_maximum_possible_absolute_error_mv':maxerr,label+'_vpp_pass':maxerr<=5,label+'_ac_rms_mv':rms,label+'_ac_rms_error_mv':rms-row['reference_ac_rms_mv'],label+'_ac_rms_pass':abs(rms-row['reference_ac_rms_mv'])<=1})
        totals_rows.append(row)
    configuration_results.append({'point_id':pid,'component_residuals':group_results,'amplitude_loco':metric(evaluate(conf,'amplitude',am,avc),1),'phase_loco':metric(evaluate(conf,'phase',pm,pvc),1)})
for axis,bykey in buckets.items():
    for key,sets in bykey.items():
        bykey[key]={k:metric(v,1) if v else None for k,v in sets.items()}
totals_stats={}
for label in ('training','loco'):
    totals_stats[label]={'vpp_estimated_error':metric([r[label+'_vpp_error_mv'] for r in totals_rows],5),'vpp_conservative_maximum_absolute_error_mv':max(r[label+'_vpp_maximum_possible_absolute_error_mv'] for r in totals_rows),'vpp_conservative_pass_count':sum(r[label+'_vpp_pass'] for r in totals_rows),'ac_rms_error':metric([r[label+'_ac_rms_error_mv'] for r in totals_rows],1),'numerical_method':'2048 uniform samples, derivative sign-change root refinement, and total-Vpp bound sum(abs(A)*n^2)*(2*pi/2048)^2/4. Bound applies even if an extremum has no detected sign-change bracket.'}
# Only H1 amplitude changes from the highest-jitter C068 configuration.
ncs=[{'order':h,'frequency_hz':10000*h,'amplitude_mVpp':180 if h==1 else 30,'amplitude_peak_mv':90 if h==1 else 15,'sine_phase_deg':0 if h==1 else 180,'relative_phase_deg':0 if h==1 else 180} for h in (1,14,15,16)]
nlow,nupper,nbound=extrema_bounds([x['order'] for x in ncs],[x['amplitude_peak_mv'] for x in ncs],[x['sine_phase_deg'] for x in ncs],16384)
ntruth_rms=math.sqrt(math.fsum(x['amplitude_peak_mv']**2 for x in ncs)/2)
dense=[math.fsum(x['amplitude_peak_mv']*math.sin(x['order']*math.tau*k/262144+math.radians(x['sine_phase_deg'])) for x in ncs) for k in range(262144)]
assert abs(max(dense)-min(dense)-nlow)<1e-4 and 50<=nlow<=250
next_plan={'point_id':next_id,'components':ncs,'ideal_total_vpp_mv':nlow,'ideal_ac_rms_mv':ntruth_rms,'method':'16384 derivative brackets, 32 bisections per sign-change root; independently checked with 262144 uniform samples.','reference_vpp_numerical_upper_bound_mv':nupper,'dense_grid_total_vpp_mv':max(dense)-min(dense),'status':'planned_not_measured','source_settings_confirmed':False,'measurement_mode':1,'source_load_ohm':50,'physical_termination_ohm':51,'physical_termination_location':'filter input','source_offset_v':0,'external_interference':False,'expected_orders':[1,14,15,16],'expected_component_count':4,'source_waveform':'H1 plus H14/H15/H16 only','base_frequency_hz':10000,'expected_fundamental_hz':10000,'coverage_family':'fundamental_strength_control','planned_dataset_role':'strong_fundamental_control_training_candidate','planned_eligible_for_main_calibration_fit':True,'control_reference_point_id':'C068_CONV_H1_H14_H15_H16_F10K_PHASE180','intentionally_changed_parameters':{'H1_amplitude_mVpp':{'control':80,'planned':180}},'selection_rationale':'C068 H16 fixed-offset residual lower bound is the largest observed. High-order centered phase fluctuations strongly share an order-scaled common mode. Increase H1 only to test reference-phase stability; correlation does not establish a hardware cause.','initial_fit_report':str(json_path),'independent_validation':False}
dataset_manifest=[]
for conf in configs:
    dataset_manifest.append({k:conf[k] for k in ('point_id','summary_path','summary_sha256_before_fit','csv_path','csv_sha256','source_signature','reference','indices','raw_records')})
state={'created_china_standard_time':datetime.now(timezone(timedelta(hours=8))).isoformat(),'stage':'initial_offline_fit_after_C070','applied_to_firmware':False,'independent_board_acceptance_completed':False,'official_collection':{'groups':68,'usable_records':2176,'includes_four_0_360_degree_repeats':True,'extra_diagnostics_and_retests_excluded_from_official_count':True},'training':{'source_configurations':64,'frames':2048,'amplitude_observations':8256,'relative_phase_observations_excluding_H1':6208,'physical_duplicate_policy':'C027/C038/C049/C060 and C009R2 not used as additional training configurations; diagnostics and unresolved references excluded.','manifest':dataset_manifest,'exclusions':excluded},'methods':{'amplitude_equation':'A_corrected=A_raw*(1+sum(delta_coefficient[j]*basis[j])). x=f/500000. frequency_cubic basis=[1,x,x^2,x^3]. Existing six-parameter basis appends x*w,x^2*w, w=1-clip(A_raw/50,0,1).','phase_equation':'theta_corrected=wrap[0,360)(theta_raw-(h(n*f1)-n*h(f1))). h(f) uses coefficient degrees and x=f/500000. coupled_quartic powers=[0,2,3,4]; no linear term because it cancels identically in relative phase.','objective':'Each whole source configuration has equal total least-squares weight; components within a configuration share that weight. Fit configuration means, evaluate every frame.','least_squares_solver':'Column-scaled, twice-reorthogonalized modified Gram-Schmidt QR.','cross_validation':'Leave one physically unique source configuration out, refit on all other configurations, evaluate all 32 held-out frames. Also leave an entire base frequency out as a coverage diagnostic. No random frame split.','model_selection':'Minimum configuration-equalized leave-one-configuration-out RMSE among the stated candidate family. These same folds tune model choice; there is no nested CV and no independent acceptance claim.','circular_statistics':'Shortest wrapped phase residuals and circular configuration means. Constant-offset floor from half the minimum circular covering arc over all32 records.','rms_reconstruction':'sqrt(sum(corrected_peak_amplitude^2)/2), no DC term.','vpp_reconstruction':totals_stats['training']['numerical_method']},'models':models,'selection':selection,'baselines':baselines,'configuration_results':configuration_results,'residuals_by_axis':buckets,'intrinsic_phase_jitter':intrinsic,'common_mode_diagnostics':correlation,'totals':totals_stats,'same_configuration_retest':{conf['point_id']:{'amplitude':metric(evaluate(conf,'amplitude',am,ac),1),'phase':metric(evaluate(conf,'phase',pm,pc),1),'independent_source_configuration':False,'used_for_training':False} for conf in repeats},'proposed_coefficients':{'amplitude_model':am,'amplitude_delta_coefficients':ac,'phase_model':pm,'phase_transfer_coefficients_degrees':pc,'phase_transfer_coefficients_radians':[math.radians(x) for x in pc],'phase_transfer_powers':[0,2,3,4] if pm=='coupled_quartic' else ([0,2,3] if pm=='coupled_cubic' else [2,3,4]),'applied':False},'limits_and_pending_work':['All fit results are offline diagnostics; firmware coefficients and algorithms remain unchanged.','Phase max-per-frame target stays1degree. Fixed coefficients cannot make all batches pass when their intrinsic covering-arc half-width exceeds1degree.','No full-frequency quantified amplitude/phase transfer reference for the source-bias-filter chain is available; reference remains acknowledged source settings.','Three-component, mixed-order/independent-phase, weak-fundamental, intermediate/extreme amplitude and independent held-out configurations remain incomplete.','The31.25kHz/H16 frequency-grid defect remains unresolved.','Reserved independent frequency/amplitude/phase configurations have not been used for this fit.'],'next_reference_plan':str(next_plan_path),'artifacts':{'json':str(json_path),'report':str(report_path),'components_csv':str(component_path),'totals_csv':str(totals_path),'reproduction_script':str(script_path)}}
# Preserve parameter-specific usage; C010 remains held out from the initial frequency fit.
updates=[]
for conf in configs:
    p=Path(conf['summary_path']); original=p.read_bytes()
    assert hashlib.sha256(original).hexdigest()==conf['summary_sha256_before_fit']
    obj=json.loads(original.decode('utf-8-sig')); usage=obj.setdefault('fit_usage',{})
    for kind in ('amplitude','phase'):
        usage[kind+'_initial_fit']={'report':str(json_path),'model':selection[kind],'source_configuration_role':'training','offline':True,'applied_to_firmware':False}
        if kind+'_fitted' in usage: usage[kind+'_fitted']=True
    obj['used_for_fitting']=True
    obj['fitting_status']='已参加C070之后的幅相离线初拟合；初拟合系数尚未应用到固件，逐帧1°相位及独立实板验收未完成。频率拟合角色按fit_usage与原资格字段分别保留。'
    encoded=(json.dumps(obj,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode('utf-8')
    updates.append((p,original,encoded))
    next(x for x in dataset_manifest if x['point_id']==conf['point_id'])['summary_sha256_after_fit']=hashlib.sha256(encoded).hexdigest()
coverage_path=RD/'coverage_plan.json'; cov_original=coverage_path.read_bytes()
coverage=json.loads(cov_original.decode('utf-8-sig'))
assert coverage['next_point']['id']=='AMPLITUDE_PHASE_INITIAL_FIT_AFTER_C070'
coverage['initial_amplitude_phase_fit']={'report':str(json_path),'markdown_report':str(report_path),'reproduction_script':str(script_path),'stage':'offline_initial','training_configurations':64,'training_frames':2048,'selected_models':selection,'applied_to_firmware':False,'independent_acceptance_completed':False}
coverage['status']='20kHz相位扫描及10/30kHz高阶相位五点已采齐；幅相离线初拟合与整组交叉验证完成，新系数未应用。下一点C071仅提高H1幅度，验证高阶相位公共波动；弱基波、混合独立相位、极端组合、独立实板验收及H16端点修复待完成。'
coverage['next_point']={'id':next_id,'components':ncs,'ideal_total_vpp_mv':nlow,'ideal_ac_rms_mv':ntruth_rms,'reference_plan':str(next_plan_path),'source_offset_v':0,'external_interference':False,'termination_ohm':51,'termination_location':'filter input'}
coverage['phase_family']['fundamental_strength_controls']=[{'point':next_id,'control_reference_point':'C068_CONV_H1_H14_H15_H16_F10K_PHASE180','status':'planned_not_measured','reference_plan':str(next_plan_path)}]
coverage['known_issues'].append({'id':'phase_jitter_after_initial_amplitude_phase_fit','report':str(json_path),'harmonic_batches_with_constant_offset_floor_above_1_degree':sum(x['constant_correction_cannot_meet_1deg'] for x in intrinsic),'total_harmonic_batches':len(intrinsic),'maximum_constant_offset_floor_deg':max(x['best_constant_offset_max_error_lower_bound_deg'] for x in intrinsic),'status':'Fixed coefficients alone cannot satisfy every-frame1degree acceptance; common-mode correlation is diagnostic only, cause not established.'})
updates.append((coverage_path,cov_original,(json.dumps(coverage,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode('utf-8')))
fit_note=f"幅相离线初拟合已完成：64个不同源配置、2048帧，已排除纯基波诊断、异常原批、四组0°/360°物理重复及C009R2额外重复。幅度采用{am}，相位采用{pm}；按整组配置交叉验证，全部为离线结果，新系数尚未应用到固件。{sum(x['constant_correction_cannot_meet_1deg'] for x in intrinsic)}/{len(intrinsic)}个谐波批次即使采用最优固定相位偏移仍无法使全部32条达到1°。报告docs/calibration16_records/{report_path.name}，机器数据同名JSON；可复现脚本docs/{script_path.name}。"
next_note=f"下一正式点C071（10kHz高阶强基波对照）：仅保留4分量，H1=10 kHz/180 mVpp/0°，H14=140 kHz/30 mVpp/180°，H15=150 kHz/30 mVpp/180°，H16=160 kHz/30 mVpp/180°。理想总Upp{nlow:.6f} mV、交流Urms{ntruth_rms:.6f} mV；与C068相比仅H1幅度由80改180 mVpp。保持常规、源50 Ω、滤波器输入端51 Ω接牢、软件倍率1.0、源偏置0 V、无干扰。调好且稳定后回复ok，再采32条完整有效记录。计划文件docs/calibration16_records/{next_plan_path.name}。本点为训练/诊断候选，不作为独立验收。"
for name in ('task.md','progress.md','handoff.md','calibration16_protocol.md'):
    p=ROOT/'docs'/name; old=p.read_bytes(); text=old.decode('utf-8'); nl='\r\n' if '\r\n' in text else '\n'
    matches=[line for line in text.splitlines() if line.startswith('- 下一步：C066～C070五点已补齐') or line.startswith('下一步：C066～C070五点已补齐')]
    assert len(matches)==1,name
    oldline=matches[0]; prefix='- ' if oldline.startswith('- ') else ''
    text=text.replace(oldline,prefix+fit_note+nl+('' if prefix else nl)+prefix+next_note,1)
    assert text.count('下一正式点C071')==1
    updates.append((p,old,text.encode('utf-8')))
# Human report, including explicit scope and a controlled next experiment.
lines=['# C070之后的幅相离线初拟合','', '正式采集累计68组、2176条有效记录；含4组0°/360°重复。拟合使用64个不同源配置、2048帧，含8256个分量幅度观测及6208个非H1相对相位观测。异常参考、纯基波诊断、物理重复、C017不完整原批均排除。C009R2仅作同配置复测，不增加训练权重。','', '所有结果均为离线重算。新系数尚未应用，固件未修改或烧录；独立实板验收未完成。C010只对频率初拟合留出，本轮按其既有幅相候选资格参与训练，不能再作为本轮独立幅相验证。','', '每个源配置等权、配置内各分量均分权重，以配置均值拟合，按全部帧评价。整组配置留一交叉验证；另做整个基频留出。模型选择也使用这些留一结果，未做嵌套交叉验证，不能将其视为最终独立验收。','', '| 类型/模型 | 配置等权LOCO RMSE | 逐观测LOCO RMSE | 训练最大误差 | LOCO最大误差 | 单位 |','| --- | ---: | ---: | ---: | ---: | --- |']
for kind,candidates in models.items():
    for name,obj in candidates.items():
        lines.append(f"| {kind}/{name}{'（初选）' if selection[kind]==name else ''} | {obj['configuration_equalized_loco_rmse']:.6f} | {obj['leave_one_configuration_out']['rmse']:.6f} | {obj['training']['maximum_absolute_error']:.6f} | {obj['leave_one_configuration_out']['maximum_absolute_error']:.6f} | {'峰值mV' if kind=='amplitude' else '°'} |")
lines+=['', '幅度：A校准=A原始×[1+Σδj·basisj]，x=f/500000；三次频率模型basis=[1,x,x²,x³]。候选六参数模型另含x·w、x²·w，w=1−clip(A原始/50,0,1)。','', '相位：θ校准=wrap[0,360)(θ原始−[h(nf1)−n·h(f1)])。h(f)系数单位为度，四次耦合模型幂次[0,2,3,4]。频率一次项在相对相位中恒相消，因此没有拟合不可辨识的共同纯时延。','',f'幅度初选：{am}；δ系数={ac}。','',f'相位初选：{pm}；h(f)系数（度）={pc}。','', '| 离线重建 | 总Upp保守最大误差/mV | 总Upp保守通过帧/2048 | 交流RMS最大误差/mV | RMS通过帧/2048 |','| --- | ---: | ---: | ---: | ---: |']
for label,obj in totals_stats.items(): lines.append(f"| {label} | {obj['vpp_conservative_maximum_absolute_error_mv']:.6f} | {obj['vpp_conservative_pass_count']} | {obj['ac_rms_error']['maximum_absolute_error']:.6f} | {obj['ac_rms_error']['pass_count']} |")
lines+=['','峰峰值从全部校准后分量按相对相位重建，包含2048点网格、导数根细化及二阶导数界；上表用包含数值误差界的保守误差验收。交流RMS为sqrt(ΣApeak²/2)，不包含直流。这里只核验幅相重建结果，不修复或验收31.25kHz/H16的频率网格问题。','',f"{sum(x['constant_correction_cannot_meet_1deg'] for x in intrinsic)}/{len(intrinsic)}个谐波批次的最小圆周覆盖弧半宽大于1°。因此即使逐批选择最优固定偏移，也无法让本批32条全部满足1°。不能用均值通过、平滑显示值或放宽门限代替逐帧验收。",'', '| 批次/谐波 | 最优固定偏移后最大误差下界/° |','| --- | ---: |']
for obj in sorted(intrinsic,key=lambda x:x['best_constant_offset_max_error_lower_bound_deg'],reverse=True)[:10]: lines.append(f"| {obj['point_id']}/H{obj['harmonic_order']} | {obj['best_constant_offset_max_error_lower_bound_deg']:.6f} |")
lines+=['','| 基频/Hz | 阶次缩放公共波动解释比例中位数 | 两两相位波动相关系数中位数 |','| --- | ---: | ---: |']
for f in sorted({x['base_frequency_hz'] for x in correlation}):
    rows=[x for x in correlation if x['base_frequency_hz']==f]
    lines.append(f"| {f} | {statistics.median(x['harmonic_order_scaled_common_mode_explained_fraction'] for x in rows):.6f} | {statistics.median(x['median_pairwise_correlation'] for x in rows):.6f} |")
lines+=['','高阶波动存在明显公共分量，与共享基波相位估计误差被阶次放大的机制一致。这是诊断线索，尚不能证实硬件或具体算法原因；计算公共分量时使用了已知参考，不能把这一步直接当作可部署校正。','', '分阶次、分量频率、基频、分量幅度、源相位和分量数量的训练/留一残差，以及每一批的逐参数结果，完整保存在JSON与两个CSV中。对同频多相位的大量记录不能声称覆盖了连续参数范围。','', '下一点采用C068的频率、谐波幅度和相位，只把H1从80提高到180 mVpp，观察高阶公共波动是否随参考分量增强而改善。它是控制变量训练/诊断配置；后续仍需弱基波、稀疏混合阶次、各谐波独立相位、三分量、极端幅度及真正留出的实板验收。','', '| 下一点分量 | 频率/kHz | 幅度/mVpp | 相位/° |','| --- | ---: | ---: | ---: |']
for comp in ncs: lines.append(f"| H{comp['order']} | {comp['frequency_hz']/1000:g} | {comp['amplitude_mVpp']:g} | {comp['sine_phase_deg']:g} |")
lines+=['',f'理想合成总Upp {nlow:.9f} mV、交流RMS {ntruth_rms:.9f} mV。源50 Ω、滤波器输入端51 Ω、软件倍率1.0、偏置0 V、常规模式、无外加干扰。待用户确认后采集。','', '参考平面仍取用户确认的信号源输出；没有完整逐频幅相参考表。DMA丢块计数、串口有效记录、显示平滑与单帧输出的含义保持分别记录。','',f'机器报告：{json_path.name}；逐分量残差：{component_path.name}；逐帧总量：{totals_path.name}。','',f'复现脚本：{script_path}；只依赖Python标准库，不安装依赖。默认运行只读重算截至C070的初拟合，不更新测量或进度记录；--write-results仅用于首次C070分析落盘阶段。','']
report='\n'.join(lines)
import io
def csv_bytes(records):
    buf=io.StringIO(newline=''); w=csv.DictWriter(buf,fieldnames=list(records[0]))
    w.writeheader(); w.writerows(records); return buf.getvalue().encode('utf-8')
comp_bytes=csv_bytes(component_rows); total_bytes=csv_bytes(totals_rows)
state['artifact_sha256']={'component_residuals_csv':hashlib.sha256(comp_bytes).hexdigest(),'frame_totals_csv':hashlib.sha256(total_bytes).hexdigest(),'report_markdown':hashlib.sha256(report.encode('utf-8')).hexdigest(),'reproduction_script':hashlib.sha256(script_path.read_bytes()).hexdigest()}
def jbytes(x): return (json.dumps(x,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode('utf-8')
new_files=[(json_path,jbytes(state)),(report_path,report.encode('utf-8')),(component_path,comp_bytes),(totals_path,total_bytes),(next_plan_path,jbytes(next_plan))]
for p,old,new in updates: assert p.resolve().is_relative_to(ROOT.resolve()) and p.read_bytes()==old
for p,data in new_files: assert p.resolve().is_relative_to(ROOT.resolve()) and not p.exists()
for p,data in new_files:
    with p.open('xb') as f: f.write(data)
for p,old,new in updates:
    with p.open('r+b') as f:
        assert f.read()==old
        f.seek(0); f.write(new); f.truncate()
print(json.dumps({'saved':True,'report_json':str(json_path),'report_markdown':str(report_path),'selected_models':selection,'training_configurations':64,'training_frames':2048,'amplitude_loco':models['amplitude'][am]['leave_one_configuration_out'],'phase_loco':models['phase'][pm]['leave_one_configuration_out'],'totals':totals_stats,'next_point':next_id,'next_ideal_vpp_mv':nlow,'next_ideal_ac_rms_mv':ntruth_rms,'firmware_modified':False},ensure_ascii=False,indent=2))

