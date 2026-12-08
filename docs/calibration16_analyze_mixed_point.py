import csv,json,math,statistics,hashlib,sys
from pathlib import Path

root=Path(r'D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting')
rd=root/'docs'/'calibration16_records'
point=sys.argv[1]
assert '--confirmed-by-user' in sys.argv[3:], 'User confirmation must apply to this point.'
next_plan_path=Path(sys.argv[2])
next_source=json.loads(next_plan_path.read_text(encoding='utf-8-sig'))
next_id=next_source['point_id']
assert next_source['status']=='planned_not_measured' and not next_source['source_settings_confirmed']
assert not list(rd.glob(next_id+'_20*.csv'))

code,next_code=point.split('_')[0],next_id.split('_')[0]
assert point.startswith(code+'_')
assert next_id.startswith(next_code+'_')
plan_path=rd/(point+'_reference_plan.json')
coverage_path=rd/'coverage_plan.json'
csvs=list(rd.glob(point+'_20*.csv'))
assert len(csvs)==1, f'Ambiguous capture: {csvs}'
csv_path=csvs[0]; stem=csv_path.stem
meta_path=csv_path.with_suffix('.json')
summary_path=rd/(stem+'_summary.json')
report_path=rd/(stem+'_report.md')
assert next_plan_path.resolve()==(rd/(next_id+'_reference_plan.json')).resolve()
originals={p:p.read_bytes() for p in (plan_path,coverage_path,meta_path)}
plan=json.loads(originals[plan_path].decode('utf-8-sig'))
coverage=json.loads(originals[coverage_path].decode('utf-8-sig'))
meta=json.loads(originals[meta_path].decode('utf-8-sig'))
assert coverage['next_point']['id']==plan['point_id']==meta['point_id']==point
assert plan['status']=='planned_not_measured' and plan['source_settings_confirmed'] is False
assert meta['error'] is None and meta['requested_usable_records']==32
assert not any(p.exists() for p in (summary_path,report_path))
assert not any(x['point']==point for x in coverage['phase_family']['completed_configurations'])
cs=plan['components']; orders=[x['order'] for x in cs]; expected_count=len(cs)
base_hz=plan['base_frequency_hz'];empty_slots=list(range(expected_count,5))
assert 2<=expected_count<=5 and orders[0]==1 and len(set(orders))==expected_count
assert all(1<=h<=16 for h in orders)
assert plan['expected_orders']==orders and plan['expected_component_count']==expected_count
assert all(x['frequency_hz']==base_hz*x['order'] and 10000<=x['frequency_hz']<=500000 for x in cs)
assert cs[0]['sine_phase_deg']==0 and cs[0]['relative_phase_deg']==0
assert all(x['amplitude_peak_mv']==x['amplitude_mVpp']/2 and x['amplitude_peak_mv']>0 for x in cs)
assert all(x['relative_phase_deg']==x['sine_phase_deg']%360 for x in cs)
for checked in (plan,next_source):
    assert checked['measurement_mode']==1 and checked['source_load_ohm']==50 and checked['physical_termination_ohm']==51
    assert checked['source_offset_v']==0 and checked['external_interference'] is False

with csv_path.open(encoding='utf-8-sig',newline='') as f:
    dr=csv.DictReader(f); raw=list(dr); columns=dr.fieldnames
head=['record_type','schema_version','block_sequence','sample_rate_nominal_hz','sample_rate_calibrated_hz','mode','input_load_factor','voltage_scale','valid','component_count','fundamental_raw_hz','fundamental_unsnapped_hz','fundamental_frame_hz','fundamental_display_hz','vpp_frame_mv','rms_frame_mv','vpp_display_mv','rms_display_mv','dc_adc_fit_mv']
slot=['harmonic_order','frequency_raw_hz','frequency_calibrated_hz','amplitude_raw_peak_mv','amplitude_frame_peak_mv','amplitude_display_peak_mv','phase_raw_rad','relative_phase_raw_deg','phase_calibrated_rad','relative_phase_calibrated_deg']
expected=head+[f'row{i}_{k}' for i in range(5) for k in slot]+['adc_min_mv','adc_max_mv','adc_mean_mv','adc_ac_rms_mv','saturated_count','dma_overrun_count','adc_error_code']
assert columns==expected and len(columns)==len(set(columns))==76
rows=[]; parsed=[]; indices=[]; excluded=[]
qcount={k:0 for k in ['missing_component_records','saturated_records','adc_error_records','nonzero_empty_slot_records','schema_mismatch_records','mode_mismatch_records','scaling_mismatch_records','raw_frequency_mismatch_records','raw_valid_false_records']}
for i,row in enumerate(raw,1):
    assert None not in row and all(v is not None for v in row.values())
    n={k:float(v) for k,v in row.items() if k!='record_type'}
    assert all(math.isfinite(v) for v in n.values())
    parsed.append(n)
    bad={
      'schema_mismatch_records':row['record_type']!='CAL' or n['schema_version']!=2,
      'mode_mismatch_records':n['mode']!=1,
      'scaling_mismatch_records':n['input_load_factor']!=1 or n['voltage_scale']!=1,
      'raw_valid_false_records':n['valid']!=1,
      'missing_component_records':n['component_count']!=expected_count or [n[f'row{j}_harmonic_order'] for j in range(expected_count)]!=orders,
      'raw_frequency_mismatch_records':abs(n['fundamental_raw_hz']-base_hz)>base_hz*0.005 or any(abs(n[f'row{j}_frequency_raw_hz']-c['frequency_hz'])>0.005*c['frequency_hz'] for j,c in enumerate(cs)),
      'nonzero_empty_slot_records':any(n[f'row{j}_{k}']!=0 for j in empty_slots for k in slot),
      'saturated_records':n['saturated_count']!=0,
      'adc_error_records':n['adc_error_code']!=0}
    reasons=[k for k,v in bad.items() if v]
    for k in reasons: qcount[k]+=1
    if reasons: excluded.append({'data_record_index_1_based':i,'block_sequence':int(n['block_sequence']),'reasons':reasons})
    else: rows.append(n); indices.append(i)
assert len(rows)==32, json.dumps({'usable':len(rows),'excluded':excluded})
assert len({n['block_sequence'] for n in rows})==32
assert meta['accepted_records']==len(raw)
assert meta['usable_records']==sum(n['valid']==1 and n['saturated_count']==0 and n['adc_error_code']==0 for n in parsed)

def synthesize(components):
    terms=[(c['order'],c['amplitude_mVpp']/2,math.radians(c['sine_phase_deg'])) for c in components]
    def wave(t): return sum(a*math.sin(h*t+p) for h,a,p in terms)
    def der(t): return sum(h*a*math.cos(h*t+p) for h,a,p in terms)
    roots=[]; left=0.; fl=der(left)
    for j in range(1,16385):
        right=math.tau*j/16384; fr=der(right)
        if abs(fl)<1e-12: roots.append(left)
        if fl*fr<0:
            lo,hi,flo=left,right,fl
            for _ in range(55):
                mid=(lo+hi)/2; fm=der(mid)
                if flo*fm<=0: hi=mid
                else: lo=mid; flo=fm
            roots.append((lo+hi)/2)
        left,fl=right,fr
    unique=[]
    for t in sorted(roots):
        if not unique or abs(t-unique[-1])>1e-10: unique.append(t)
    values=[wave(t) for t in unique+[0.,math.tau]]
    minimum,maximum=min(values),max(values)
    dense=[wave(math.tau*k/262144) for k in range(262144)]
    vpp=maximum-minimum; dense_vpp=max(dense)-min(dense)
    assert abs(vpp-dense_vpp)<1e-4
    return {'ideal_total_vpp_mv':vpp,'ideal_ac_rms_mv':math.sqrt(sum(a*a for _,a,_ in terms)/2),'minimum_mv':minimum,'maximum_mv':maximum,'stationary_points_checked':len(unique),'method':'Bracket derivative sign changes across 16384 intervals, bisect 55 times, evaluate stationary points and endpoints; independently verify with 262144 samples.','dense_grid_total_vpp_mv':dense_vpp,'dense_grid_absolute_difference_mv':abs(vpp-dense_vpp)}
truth=synthesize(cs)
assert abs(truth['ideal_total_vpp_mv']-plan['ideal_total_vpp_mv'])<1e-9
assert abs(truth['ideal_ac_rms_mv']-plan['ideal_ac_rms_mv'])<1e-12
ncs=next_source['components']
ntruth=synthesize(ncs)
assert abs(ntruth['ideal_total_vpp_mv']-next_source['ideal_total_vpp_mv'])<1e-9
assert abs(ntruth['ideal_ac_rms_mv']-next_source['ideal_ac_rms_mv'])<1e-12
assert 50<=ntruth['ideal_total_vpp_mv']<=250
nplan=next_source
settings='，'.join(f"H{c['order']}={c['frequency_hz']/1000:g} kHz/{c['amplitude_mVpp']:g} mVpp/{c['sine_phase_deg']:g}°" for c in cs)
next_settings='，'.join(f"H{c['order']}={c['frequency_hz']/1000:g} kHz/{c['amplitude_mVpp']:g} mVpp/{c['sine_phase_deg']:g}°" for c in ncs)

def stats(v):
    return {'mean':statistics.mean(v),'median':statistics.median(v),'stddev':statistics.pstdev(v),'minimum':min(v),'maximum':max(v)}
keys=['fundamental_raw_hz','fundamental_unsnapped_hz','fundamental_frame_hz','fundamental_display_hz','vpp_frame_mv','rms_frame_mv','vpp_display_mv','rms_display_mv','adc_ac_rms_mv','adc_min_mv','adc_max_mv','adc_mean_mv','dc_adc_fit_mv']+[f'row{i}_{k}' for i in range(5) for k in ['frequency_raw_hz','frequency_calibrated_hz','amplitude_raw_peak_mv','amplitude_frame_peak_mv','amplitude_display_peak_mv']]
linear={k:stats([n[k] for n in rows]) for k in keys}
def circular(values,reference):
    x=statistics.mean([math.cos(math.radians(v)) for v in values])
    y=statistics.mean([math.sin(math.radians(v)) for v in values])
    resultant=min(1.,math.hypot(x,y)); mean=math.degrees(math.atan2(y,x))%360
    errors=[math.remainder(v-reference,360) for v in values]
    span=max(errors)-min(errors)
    assert span<180
    median=(mean+statistics.median([math.remainder(v-mean,360) for v in values]))%360
    return {'circular_mean_deg':mean,'circular_median_deg':median,'circular_stddev_deg':math.degrees(math.sqrt(max(0,-2*math.log(resultant)))),'circular_mean_error_deg':math.remainder(mean-reference,360),'maximum_absolute_error_deg':max(map(abs,errors)),'minimum_signed_error_deg':min(errors),'maximum_signed_error_deg':max(errors),'signed_error_span_deg':span,'minimum_maximum_error_after_constant_correction_deg':span/2,'constant_offset_cannot_meet_one_degree_over_this_batch':span/2>1}
phases={f"h{c['order']}_{suffix}":circular([n[f'row{i}_relative_phase_{suffix}_deg'] for n in rows],c['relative_phase_deg']) for i,c in enumerate(cs) for suffix in ('raw','calibrated')}
def check(values,reference,limit):
    mean=statistics.mean(values); maximum=max(abs(v-reference) for v in values)
    return {'reference':reference,'mean':mean,'mean_error':mean-reference,'maximum_absolute_error':maximum,'limit':limit,'pass':maximum<=limit}
specs=[('fundamental_frame_hz',base_hz,500)]+[(f'row{i}_frequency_calibrated_hz',c['frequency_hz'],500) for i,c in enumerate(cs)]+[('vpp_frame_mv',truth['ideal_total_vpp_mv'],5),('rms_frame_mv',truth['ideal_ac_rms_mv'],1)]+[(f'row{i}_amplitude_frame_peak_mv',c['amplitude_peak_mv'],1) for i,c in enumerate(cs)]
checks={k:check([n[k] for n in rows],ref,limit) for k,ref,limit in specs}
for c in cs[1:]:
    h=c['order']; p=phases[f'h{h}_calibrated']
    checks[f'h{h}_relative_phase_deg']={'reference':c['relative_phase_deg'],'mean':p['circular_mean_deg'],'mean_error':p['circular_mean_error_deg'],'maximum_absolute_error':p['maximum_absolute_error_deg'],'limit':1,'pass':p['maximum_absolute_error_deg']<=1}
dspecs=[('fundamental_display_hz',base_hz,500),('vpp_display_mv',truth['ideal_total_vpp_mv'],5),('rms_display_mv',truth['ideal_ac_rms_mv'],1)]+[(f'row{i}_amplitude_display_peak_mv',c['amplitude_peak_mv'],1) for i,c in enumerate(cs)]
display={k:check([n[k] for n in rows],ref,limit) for k,ref,limit in dspecs}
failed=[k for k,v in checks.items() if not v['pass']]
quality={'captured_records':len(raw),'usable_records':len(rows),'invalid_records':len(excluded),'invalid_record_fraction':len(excluded)/len(raw),'distinct_block_sequences':len({n['block_sequence'] for n in parsed}),'usable_distinct_block_sequences':len({n['block_sequence'] for n in rows}),**qcount,'discarded_lines_during_capture':meta['discarded_lines'],'dma_software_overrun_count_start':int(parsed[0]['dma_overrun_count']),'dma_software_overrun_count_end':int(parsed[-1]['dma_overrun_count']),'dma_software_overrun_count_delta':int(parsed[-1]['dma_overrun_count']-parsed[0]['dma_overrun_count']),'dma_overrun_counter_monotonic':all(b['dma_overrun_count']>=a['dma_overrun_count'] for a,b in zip(parsed,parsed[1:])),'dma_overrun_interpretation':'Cumulative software ADC-block overrun counter, not UART missing records. Statistics refer to processed serial records, not uninterrupted ADC sampling.','expected_component_count':expected_count,'expected_orders':orders,'empty_slot_indices_zero_based':empty_slots,'raw_fundamental_setting_check_center_hz':base_hz,'raw_fundamental_setting_check_tolerance_hz':base_hz*0.005,'raw_frequency_setting_check_note':'0.5% screens source-setting consistency only; calibrated frequency acceptance is maximum absolute error <=500 Hz.'}
reference={'source_waveform':plan['source_waveform'],'fundamental_hz':base_hz,'source_offset_v':0,'external_interference':False,'source_load_ohm':50,'measurement_mode':1,'input_load_factor':1.,'voltage_scale':1.,'analog_chain':['signal source','bias module','filter','ADC'],'reference_plane':'signal-source output before bias module and filter','reference_plane_limitation':'Source settings acknowledged by the user; a full-frequency quantified amplitude/phase transfer table for the source-bias-filter chain is not available.','components':cs,'expected_input_vpp_mv':truth['ideal_total_vpp_mv'],'expected_input_ac_rms_mv':truth['ideal_ac_rms_mv'],'confirmation':f'User replied ok to the {code} settings shown in this chat. The source components, amplitudes and phases in this reference plan, source50ohm display, filter-input51ohm termination, factor1.0, zero source offset, conventional mode and no added interference were acknowledged before capture. Measured values do not define the reference.','input_termination_ohm':51,'input_termination_location':'SMA tee shunt at filter-module input','termination_confirmation':'Included in the settings acknowledged by the user; physical resistance and software factor recorded separately.'}
role=plan['planned_dataset_role']
bucket=coverage['phase_family'].setdefault('mixed_order_configurations',[])
current_entries=[e for e in bucket if e['point']==point]
assert len(current_entries)==1 and current_entries[0]['status']=='planned_not_measured'
fit_status=f'{code}混合配置已采32条；本批尚未用于拟合，冻结初拟合仍截止C070，新系数尚未应用；极端组合及独立实板验收待完成。'
sha=hashlib.sha256(csv_path.read_bytes()).hexdigest()
summary={'point_id':point,'planned_point_id':point,'csv_path':str(csv_path),'csv_sha256':sha,'records':len(rows),'raw_records':len(raw),'reference_status':'confirmed_by_user_acknowledgment_and_component_check','dataset_role':role,'eligible_for_main_calibration_fit':True,'confirmed_reference':reference,'reference_synthesis_verification':truth,'statistics':linear,'phase_statistics':phases,'current_calibrated_errors_mean':{k:v['mean_error'] for k,v in checks.items()},'current_acceptance_checks':checks,'display_acceptance_checks':display,'display_acceptance_note':'Smoothed display statistics do not substitute for single-frame acceptance.','all_current_acceptance_checks_pass':not failed,'failed_parameters':failed,'quality':quality,'analysis_data_record_indices_1_based':indices,'unusable_records':excluded,'used_for_fitting':False,'firmware_directory':str(root/'EIDE'/'build'/'BoardTesting'/'frequency_initial_20261204_232640'),'frequency_coefficient_macro':'1.000075246','firmware_provenance_note':'Last recorded successful flash; no current-flash readback or mutation performed during this capture.','fitting_status':fit_status,'base_frequency_hz':base_hz,'coverage_family':plan['coverage_family']}

current_firmware=coverage.get('current_firmware',{})
summary['firmware_directory']=plan.get('firmware_directory') or current_firmware.get('build_directory') or summary['firmware_directory']
summary['firmware_hex_sha256']=plan.get('firmware_hex_sha256') or current_firmware.get('hex_sha256')
summary['firmware_flash_receipt']=plan.get('firmware_flash_receipt') or current_firmware.get('flash_receipt')
summary['firmware_provenance_note']='Last verified flash recorded in the reference plan/current coverage; no MCU Flash read or write performed during this acquisition.'

fit_path=Path(coverage['initial_amplitude_phase_fit']['report'])
fit=json.loads(fit_path.read_text(encoding='utf-8-sig'))
assert not fit['applied_to_firmware']
assert fit['selection']=={'amplitude':'frequency_cubic','phase':'coupled_quartic'}
ac=fit['models']['amplitude']['frequency_cubic']['coefficients']
pc=fit['models']['phase']['coupled_quartic']['coefficients']
prediction={}
for i,c in enumerate(cs):
    x=c['frequency_hz']/500000.; b=base_hz/500000.; h=c['order']
    gain=1+ac[0]+ac[1]*x+ac[2]*x*x+ac[3]*x*x*x
    ae=[n[f'row{i}_amplitude_raw_peak_mv']*gain-c['amplitude_peak_mv'] for n in rows]
    offset=pc[0]*(1-h)+pc[1]*(x*x-h*b*b)+pc[2]*(x**3-h*b**3)+pc[3]*(x**4-h*b**4)
    pe=[math.remainder(n[f'row{i}_relative_phase_raw_deg']-offset-c['relative_phase_deg'],360) for n in rows]
    prediction[f'h{h}']={'amplitude_gain':gain,'amplitude_mean_error_mv':statistics.mean(ae),'amplitude_maximum_absolute_error_mv':max(map(abs,ae)),'amplitude_pass_all_frames':max(map(abs,ae))<=1,'phase_offset_deg':offset,'phase_circular_mean_error_deg':math.remainder(math.degrees(math.atan2(statistics.mean(math.sin(math.radians(v)) for v in pe),statistics.mean(math.cos(math.radians(v)) for v in pe))),360),'phase_maximum_absolute_error_deg':max(map(abs,pe)),'phase_pass_all_frames':max(map(abs,pe))<=1}
summary['frozen_initial_model_prediction']={'report':str(fit_path),'training_cutoff':'C070','this_configuration_used_for_fitting':False,'applied_to_firmware':False,'independent_acceptance':False,'results':prediction}

labels={'fundamental_frame_hz':'基频/Hz','vpp_frame_mv':'总峰峰值/mV','rms_frame_mv':'交流有效值/mV'}
for i,c in enumerate(cs):
    labels[f'row{i}_frequency_calibrated_hz']=f"H{c['order']}频率/Hz"
    labels[f'row{i}_amplitude_frame_peak_mv']=f"H{c['order']}峰值幅度/mV"
    labels[f"h{c['order']}_relative_phase_deg"]=f"H{c['order']}相对相位/°"
lines=[f'# {code} {base_hz/1000:g}kHz {expected_count}分量混合源配置记录','',f'原始数据：{csv_path.name}。CSV SHA256：{sha}。','','用户已回复ok确认本点源设置；常规模式，源50 Ω，滤波器输入端51 Ω端接，软件倍率1.0，源偏置0 V，无外加干扰。','','| 分量 | 频率/kHz | 源幅度/mVpp | 源相位/° | 相对参考/° |','| --- | ---: | ---: | ---: | ---: |']
for c in cs: lines.append(f"| H{c['order']} | {c['frequency_hz']/1000:g} | {c['amplitude_mVpp']:g} | {c['sine_phase_deg']:g} | {c['relative_phase_deg']:g} |")
lines+=['',f'原始{len(raw)}条，可用{len(rows)}条，无效{len(excluded)}条。全部可用记录满足76列、CAL/schema2/mode1、倍率1.0、阶次{orders}、空槽{empty_slots}全零且无饱和或ADC错误。','', '分量测量与参考采用峰值mV，源设定为mVpp。按全部32条单帧最大误差验收；相位采用圆周统计和最短圆周差。','','| 参数 | 参考值 | 实测均值 | 均值误差 | 最大绝对误差 | 目标 | 判定 |','| --- | ---: | ---: | ---: | ---: | ---: | --- |']
for k,v in checks.items(): lines.append(f"| {labels[k]} | {v['reference']:.6f} | {v['mean']:.6f} | {v['mean_error']:+.6f} | {v['maximum_absolute_error']:.6f} | ≤{v['limit']:g} | {'通过' if v['pass'] else '未通过'} |")
lines+=['','H1相对相位固定0°。冻结初拟合截止C070、尚未应用，本批未用于拟合。','','| 分量/处理 | 圆周均值/° | 圆周中位数/° | 圆周标准差/° | 最小误差/° | 最大误差/° | 误差跨度/° | 固定偏移后最大误差下界/° |','| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
for k,p in phases.items(): lines.append(f"| {k} | {p['circular_mean_deg']:.6f} | {p['circular_median_deg']:.6f} | {p['circular_stddev_deg']:.6f} | {p['minimum_signed_error_deg']:.6f} | {p['maximum_signed_error_deg']:.6f} | {p['signed_error_span_deg']:.6f} | {p['minimum_maximum_error_after_constant_correction_deg']:.6f} |")
lines+=['','本批相位误差位于小于180°的圆弧；跨度一半为最优固定偏移下最大误差的下界，不是算法修改的实测结果。','','| 原始拟合量 | 均值 | 中位数 | 总体标准差 | 最小值 | 最大值 |','| --- | ---: | ---: | ---: | ---: | ---: |']
for k in ['fundamental_raw_hz','dc_adc_fit_mv','adc_ac_rms_mv']+[f'row{i}_amplitude_raw_peak_mv' for i in range(4)]:
    v=linear[k]; lines.append(f"| {k} | {v['mean']:.6f} | {v['median']:.6f} | {v['stddev']:.6f} | {v['minimum']:.6f} | {v['maximum']:.6f} |")
lines+=['','| 显示平滑参数 | 参考值 | 实测均值 | 均值误差 | 最大绝对误差 | 目标 | 判定 |','| --- | ---: | ---: | ---: | ---: | ---: | --- |']
for k,v in display.items(): lines.append(f"| {k} | {v['reference']:.6f} | {v['mean']:.6f} | {v['mean_error']:+.6f} | {v['maximum_absolute_error']:.6f} | ≤{v['limit']:g} | {'通过' if v['pass'] else '未通过'} |")
lines+=['','显示平滑量不代替单帧验收；全部线性量统计和可用行索引保存在同名summary。', '',f"ADC软件丢块累计计数{quality['dma_software_overrun_count_start']}→{quality['dma_software_overrun_count_end']}，增量{quality['dma_software_overrun_count_delta']}；不是串口丢行数。串口丢弃行{meta['discarded_lines']}，不声称ADC全程连续无丢块。",'',f"理想总Upp {truth['ideal_total_vpp_mv']:.12f} mV、交流RMS {truth['ideal_ac_rms_mv']:.12f} mV；导数极值与262144点网格差{truth['dense_grid_absolute_difference_mv']:.12g} mV。",'','参考平面取源输出；尚无全频段逐频幅相量化表。ADC拟合直流单独诊断，不等于源偏置，不计入交流RMS。','',f'数据角色：{role}；参考已确认、训练候选、尚未用于拟合，独立验收配置继续留出。','',f"下一点{next_code}：{next_settings}；理想总Upp{ntruth['ideal_total_vpp_mv']:.9f} mV、交流RMS{ntruth['ideal_ac_rms_mv']:.9f} mV。待用户确认，尚未采集。",'']
lines+=['','| 冻结初拟合模型离线预测（未应用） | 幅度最大误差/mV | 相位最大误差/° |','| --- | ---: | ---: |']
for h,v in prediction.items():lines.append(f"| {h} | {v['amplitude_maximum_absolute_error_mv']:.6f} | {v['phase_maximum_absolute_error_deg']:.6f} |")
lines+=['','冻结初拟合截止C070。本批为后续训练候选，未参与该拟合；本点根据残差定向选择，不作为独立验收。','']
report='\n'.join(lines)
meta.update({'reference_status':summary['reference_status'],'reference':reference,'csv_sha256':sha,'summary_path':str(summary_path),'report_path':str(report_path),'dataset_role':role,'eligible_for_main_calibration_fit':True,'analysis_data_record_indices_1_based':indices,'fully_qualified_records':len(rows)})
plan.update({'status':'measured','source_settings_confirmed':True,'confirmation':f'User replied ok to {code} settings in the current chat before capture.','csv_path':str(csv_path),'csv_sha256':sha,'summary_path':str(summary_path),'report_path':str(report_path),'records':len(rows),'raw_records':len(raw),'eligible_for_main_calibration_fit':True,'used_for_fitting':False})
coverage['phase_family']['completed_configurations'].append({'point':point,'planned_point':point,'base_frequency_hz':base_hz,'harmonic_orders':orders[1:],'component_count':expected_count,'component_mVpp':[c['amplitude_mVpp'] for c in cs],'harmonic_phase_settings_deg_by_order':{f"H{c['order']}":c['sine_phase_deg'] for c in cs[1:]},'records':len(rows),'raw_records':len(raw),'invalid_records':len(excluded),'summary':str(summary_path),'dataset_role':role,'eligible_for_main_calibration_fit':True,'all_current_checks_pass':not failed,'phase_maximum_error_deg':{f'H{h}':phases[f'h{h}_calibrated']['maximum_absolute_error_deg'] for h in orders[1:]},'coverage_family':plan['coverage_family']})
current_entries[0].update({'status':'measured','summary':str(summary_path),'records':len(rows),'raw_records':len(raw)})
bucket.append({'point':next_id,'status':'planned_not_measured','reference_plan':str(next_plan_path),'harmonic_orders':[x['order'] for x in ncs],'base_frequency_hz':next_source['base_frequency_hz']})
frequency_status_note='常规频率输出修正已烧录，H16各端点实测结果按summary分别记录' if coverage.get('current_firmware',{}).get('conventional_continuous_final_frequency') else 'H16端点网格修复待完成'
coverage['status']=f'已完成{code}混合配置测量；下一点{next_code}为{len(ncs)}分量、基频{next_source["base_frequency_hz"]/1000:g}kHz的混合相位配置。冻结初拟合截止C070且未应用，极端/独立实板验收待完成；{frequency_status_note}。'
coverage['next_point']={'id':next_id,'components':ncs,'ideal_total_vpp_mv':ntruth['ideal_total_vpp_mv'],'ideal_ac_rms_mv':ntruth['ideal_ac_rms_mv'],'reference_plan':str(next_plan_path),'source_offset_v':0,'external_interference':False,'termination_ohm':51,'termination_location':'filter input'}
formal_groups=len(coverage['frequency_family']['completed_base_frequencies_hz'])+len(coverage['voltage_family']['completed_endpoint_points'])+len(coverage['phase_family']['completed_configurations'])
formal_records=len(coverage['frequency_family']['completed_base_frequencies_hz'])*coverage['per_point_records']+sum(v['records'] for v in coverage['voltage_family']['completed_endpoint_points'])+sum(v['records'] for v in coverage['phase_family']['completed_configurations'])
pm=[phases[f'h{h}_calibrated']['maximum_absolute_error_deg'] for h in orders[1:]]
nonphase_pass=all(v['pass'] for k,v in checks.items() if not k.startswith('h'))
settings='，'.join(f"H{c['order']}={c['frequency_hz']/1000:g} kHz/{c['amplitude_mVpp']:g} mVpp/{c['sine_phase_deg']:g}°" for c in cs)
next_settings='，'.join(f"H{c['order']}={c['frequency_hz']/1000:g} kHz/{c['amplitude_mVpp']:g} mVpp/{c['sine_phase_deg']:g}°" for c in ncs)
current_text=f"最新正式点{code}已采32条有效记录（原始{len(raw)}条、不可用{len(excluded)}条），基频{base_hz/1000:g}kHz、阶次{orders}完整，未用槽{empty_slots}全零，无饱和或ADC错误。源设置：{settings}。总Upp均值{linear['vpp_frame_mv']['mean']:.6f} mV、交流Urms{linear['rms_frame_mv']['mean']:.6f} mV；未通过项{','.join(failed) if failed else '无'}。数据docs/calibration16_records/{csv_path.name}及同名JSON、_summary.json、_report.md已保存。冻结初拟合截止C070，本批尚未用于拟合，新系数未应用；正式覆盖累计{formal_groups}组、{formal_records}条有效记录（含已有物理重复，诊断/额外复测另计）。"
next_orders=[x['order'] for x in ncs];next_empty=list(range(len(ncs),5))
next_text=f"下一正式点{next_code}（{len(ncs)}分量混合阶次、独立相位）：仅保留{next_settings}，其余谐波关闭。理想总Upp{ntruth['ideal_total_vpp_mv']:.6f} mV、交流Urms{ntruth['ideal_ac_rms_mv']:.6f} mV；常规、源50 Ω、滤波器输入端51 Ω接牢、软件倍率1.0、源偏置0 V、无干扰。调好且稳定后回复ok，再采32条有效记录，按{next_source['base_frequency_hz']/1000:g}kHz原始基频、阶次{next_orders}、{len(ncs)}分量及空槽{next_empty}核对。计划文件docs/calibration16_records/{next_plan_path.name}。混合配置统计脚本docs/calibration16_analyze_mixed_point.py；传入当前点、下一参考计划及--confirmed-by-user，仅在本点收到用户确认后使用。独立验收配置继续留出。"
updates=[]
for name in ('task.md','progress.md','handoff.md','calibration16_protocol.md'):
    p=root/'docs'/name; old=p.read_bytes(); text=old.decode('utf-8'); nl='\r\n' if '\r\n' in text else '\n'
    targets=[line for line in text.splitlines() if line.startswith(f'- 下一正式点{code}') or line.startswith(f'下一正式点{code}')]
    assert len(targets)==1, name
    line=targets[0]; prefix='- ' if line.startswith('- ') else ''
    replacement=prefix+current_text+nl+('' if prefix else nl)+prefix+next_text
    changed=text.replace(line,replacement,1)
    assert f'下一正式点{code}' not in changed and changed.count(f'下一正式点{next_code}')==1
    updates.append((p,old,changed.encode('utf-8')))
def encoded(obj): return (json.dumps(obj,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode('utf-8')
new_files=[(summary_path,encoded(summary)),(report_path,report.encode('utf-8'))]
updates.extend([(meta_path,originals[meta_path],encoded(meta)),(plan_path,originals[plan_path],encoded(plan)),(coverage_path,originals[coverage_path],encoded(coverage))])
for p,old,data in updates: assert p.resolve().is_relative_to(root.resolve()) and p.read_bytes()==old
for p,data in new_files: assert p.resolve().is_relative_to(root.resolve()) and not p.exists()
for p,data in new_files:
    with p.open('xb') as f: f.write(data)
for p,old,data in updates:
    with p.open('r+b') as f:
        assert f.read()==old, f'Changed before write: {p}'
        f.seek(0); f.write(data); f.truncate()
print(json.dumps({'saved':True,'point':point,'csv_path':str(csv_path),'csv_sha256':sha,'raw_records':len(raw),'usable_records':len(rows),'failed_parameters':failed,'formal_groups':formal_groups,'formal_records':formal_records,'next_point':next_id,'next_ideal_total_vpp_mv':ntruth['ideal_total_vpp_mv'],'next_ideal_ac_rms_mv':ntruth['ideal_ac_rms_mv']},ensure_ascii=False,indent=2))

