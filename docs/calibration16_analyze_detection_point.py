"""Analyze fixed weak-H2 diagnostic batches without discarding missing components."""
import copy,csv,hashlib,json,math,statistics,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
RD=ROOT/'docs/calibration16_records'
point=sys.argv[1];next_path=Path(sys.argv[2])
assert '--confirmed-by-user' in sys.argv[3:]
def read(p):return json.loads(p.read_text(encoding='utf-8-sig'))
def save(p,v,new=False):
    with p.open('x' if new else 'w',encoding='utf-8',newline='\n') as f:json.dump(v,f,ensure_ascii=False,indent=2,allow_nan=False);f.write('\n')
plan_path=RD/(point+'_reference_plan.json');plan=read(plan_path);next_plan=read(next_path)
assert plan['point_id']==point and plan['source_settings_confirmed'] and plan['user_source_confirmation_received']
assert plan['eligible_for_main_calibration_fit'] is False and plan['formal_coverage_increment']==0
assert next_plan['status']=='planned_not_measured' and not next_plan['source_settings_confirmed']
assert not next_plan['eligible_for_main_calibration_fit'] and next_plan['formal_coverage_increment']==0
for checked in (plan,next_plan):
    assert checked['measurement_mode']==1 and checked['input_load_factor']==checked['voltage_scale']==1
    assert checked['source_offset_v']==0 and checked['source_load_ohm']==50 and checked['physical_termination_ohm']==51
    assert checked['expected_orders']==[1,2] and checked['expected_component_count']==2
paths=list(RD.glob(point+'_20*.csv'));assert len(paths)==1
csv_path=paths[0];meta_path=csv_path.with_suffix('.json')
summary_path=csv_path.with_name(csv_path.stem+'_summary.json');report_path=csv_path.with_name(csv_path.stem+'_report.md')
assert not summary_path.exists() and not report_path.exists()
meta=read(meta_path);assert meta['point_id']==point and meta['error'] is None and meta['requested_usable_records']==32
with csv_path.open(encoding='utf-8-sig',newline='') as f:
    reader=csv.DictReader(f);rows=list(reader);columns=reader.fieldnames
assert len(columns)==len(set(columns))==76 and len(rows)==meta['accepted_records']
parsed=[];record_details=[];base_indices=[];detected=[];missing=[];invalid=[];patterns={}
for index,row in enumerate(rows,1):
    assert None not in row and all(v is not None for v in row.values())
    n={k:float(v) for k,v in row.items() if k!='record_type'};assert all(math.isfinite(v) for v in n.values())
    count=int(n['component_count']);assert count==n['component_count'] and 0<=count<=5
    orders=[int(n[f'row{i}_harmonic_order']) for i in range(count)]
    empty_zero=all(n[k]==0 for i in range(count,5) for k in n if k.startswith(f'row{i}_'))
    pattern=','.join(map(str,orders));patterns[pattern]=patterns.get(pattern,0)+1
    basic=n['valid']==1 and n['saturated_count']==n['adc_error_code']==0
    reasons=[]
    if row['record_type']!='CAL' or n['schema_version']!=2:reasons.append('schema_or_record_type')
    if n['mode']!=1:reasons.append('mode')
    if n['input_load_factor']!=1 or n['voltage_scale']!=1:reasons.append('scale')
    if not basic:reasons.append('base_invalid_or_saturated_or_ADC_error')
    if 1 not in orders or len(orders)!=len(set(orders)) or not set(orders)<=set((1,2)):reasons.append('unexpected_component_orders')
    if not empty_zero:reasons.append('nonzero_unused_slot')
    if basic and abs(n['fundamental_raw_hz']-plan['base_frequency_hz'])>plan['base_frequency_hz']*.005:reasons.append('fundamental_source_mismatch')
    h1_slot=orders.index(1) if 1 in orders else None;h2_slot=orders.index(2) if 2 in orders else None
    if h1_slot is not None and abs(n[f'row{h1_slot}_frequency_raw_hz']-plan['base_frequency_hz'])>plan['base_frequency_hz']*.005:reasons.append('H1_frequency_mismatch')
    if h2_slot is not None and abs(n[f'row{h2_slot}_frequency_raw_hz']-2*plan['base_frequency_hz'])>2*plan['base_frequency_hz']*.005:reasons.append('H2_frequency_mismatch')
    usable=not reasons
    record_details.append(dict(data_record_index_1_based=index,block_sequence=int(n['block_sequence']),reported_orders=orders,
        basic_valid=basic,qualified_base=usable,H2_reported=h2_slot is not None,unused_slots_all_zero=empty_zero,reasons=reasons))
    parsed.append(n)
    if usable:
        base_indices.append(index)
        if h2_slot is None:missing.append(index)
        else:detected.append((index,n,h2_slot))
    else:invalid.append(dict(data_record_index_1_based=index,reasons=reasons))
assert len({n['block_sequence'] for n in parsed})==len(parsed)
assert sum(n['valid']==1 and n['saturated_count']==n['adc_error_code']==0 for n in parsed)==meta['usable_records']==32
def stats(v):
    return dict(count=len(v),mean=statistics.mean(v),median=statistics.median(v),stddev=statistics.pstdev(v),minimum=min(v),maximum=max(v))
linear={k:stats([v[k] for v in parsed]) for k in ('fundamental_raw_hz','fundamental_frame_hz','vpp_frame_mv','rms_frame_mv','adc_min_mv','adc_max_mv','adc_mean_mv','adc_ac_rms_mv','sample_rate_nominal_hz','sample_rate_calibrated_hz')}
def circular(values,reference):
    a=statistics.mean(math.cos(math.radians(v)) for v in values);b=statistics.mean(math.sin(math.radians(v)) for v in values)
    mean=math.degrees(math.atan2(b,a))%360;R=min(1,math.hypot(a,b));e=[math.remainder(v-reference,360) for v in values]
    return dict(count=len(values),circular_mean_deg=mean,circular_stddev_deg=math.degrees(math.sqrt(max(0,-2*math.log(R)))),
        circular_mean_error_deg=math.remainder(mean-reference,360),maximum_absolute_error_deg=max(map(abs,e)),
        minimum_signed_error_deg=min(e),maximum_signed_error_deg=max(e))
complete_H2_batch=len(detected)==len(rows) and not invalid
condition=None
if detected:
    target=plan['components'][1]
    condition=dict(records=len(detected),indices_1_based=[i for i,_,_ in detected],
        amplitude_raw_peak_mv=stats([v[f'row{slot}_amplitude_raw_peak_mv'] for _,v,slot in detected]),
        amplitude_frame_peak_mv=stats([v[f'row{slot}_amplitude_frame_peak_mv'] for _,v,slot in detected]),
        phase_raw=circular([v[f'row{slot}_relative_phase_raw_deg'] for _,v,slot in detected],target['relative_phase_deg']),
        phase_calibrated=circular([v[f'row{slot}_relative_phase_calibrated_deg'] for _,v,slot in detected],target['relative_phase_deg']),
        conditional_on_detection=not complete_H2_batch,single_observation_spread_not_informative=len(detected)==1,
        scope='all_captured_records' if complete_H2_batch else 'detected_subset',
        establishes_whole_batch_phase_accuracy=False,
        note='All captured records contain H2; diagnostic statistics do not constitute independent formal acceptance.' if complete_H2_batch else 'Detection-conditioned subset; threshold selection can bias measured amplitude/phase. One observation cannot establish repeatability, and missing rows have no phase value.')
next_settings=f"H1/H2={next_plan['base_frequency_hz']/1000:g}/{2*next_plan['base_frequency_hz']/1000:g}kHz、{next_plan['components'][0]['amplitude_mVpp']:g}/{next_plan['components'][1]['amplitude_mVpp']:g}mVpp、0/359°"
next_change=next_plan.get('change_instruction',f"仅将H2幅度从{plan['components'][1]['amplitude_mVpp']:g}改为{next_plan['components'][1]['amplitude_mVpp']:g}mVpp")
phase_scope_note='H2覆盖本批全部记录；检出完整性与相位误差分别记录，诊断不等于正式验收。' if complete_H2_batch else '检出子集统计受门限筛选，不能代表整批相位准确度。'
sha=hashlib.sha256(csv_path.read_bytes()).hexdigest()
cov_path=RD/'coverage_plan.json';cov=read(cov_path)
assert cov['next_point']['id']==point
formal_before=copy.deepcopy((cov['frequency_family'],cov['voltage_family'],cov['phase_family']['completed_configurations']))
groups=len(cov['frequency_family']['completed_base_frequencies_hz'])+len(cov['voltage_family']['completed_endpoint_points'])+len(cov['phase_family']['completed_configurations'])
records=len(cov['frequency_family']['completed_base_frequencies_hz'])*32+sum(v['records'] for v in cov['voltage_family']['completed_endpoint_points'])+sum(v['records'] for v in cov['phase_family']['completed_configurations'])
assert (groups,records)==(83,2656)
summary=dict(point_id=point,csv_path=str(csv_path),csv_sha256=sha,raw_records=len(rows),records=len(rows),
    confirmed_reference=copy.deepcopy(plan),reference_status='user_confirmed_source_settings_diagnostic_only',
    dataset_role=plan['dataset_role'],eligible_for_main_calibration_fit=False,used_for_fitting=False,formal_coverage_increment=0,
    quality=dict(raw_records=len(rows),base_valid_records=meta['usable_records'],qualified_base_records=len(base_indices),
        H2_detected_records=len(detected),H2_missing_records=len(missing),invalid_base_records=len(invalid),
        H2_detection_fraction=len(detected)/len(base_indices) if base_indices else None,
        H2_missing_fraction=len(missing)/len(base_indices) if base_indices else None,
        schema_version=2,columns=76,mode=1,scaling_factors=[1,1],order_pattern_counts=patterns,
        saturated_records=sum(v['saturated_count']!=0 for v in parsed),ADC_error_records=sum(v['adc_error_code']!=0 for v in parsed),
        discarded_uart_lines=meta['discarded_lines'],unused_slots_all_zero=all(v['unused_slots_all_zero'] for v in record_details),
        dma_overrun_start=int(parsed[0]['dma_overrun_count']),dma_overrun_end=int(parsed[-1]['dma_overrun_count']),
        dma_overrun_delta=int(parsed[-1]['dma_overrun_count']-parsed[0]['dma_overrun_count'])),
    statistics=linear,per_record_detection=record_details,qualified_base_indices_1_based=base_indices,
    H2_detected_indices_1_based=[i for i,_,_ in detected],H2_missing_indices_1_based=missing,invalid_records=invalid,
    conditional_H2_statistics=condition,phase_statistics={},current_acceptance_checks={},
    H2_detection_complete=complete_H2_batch,
    whole_batch_phase_accuracy_claimed=False,formal_phase_acceptance_performed=False,
    missing_H2_phase_policy='Unavailable; zero unused-slot fields are not phase0 and not a pass.',
    conditional_statistics_scope='All captured records contain H2; diagnostic only, not independent formal acceptance.' if complete_H2_batch else 'Detected subset only; do not treat a conditional maximum error<=1degree as a whole-batch pass.',
    no_additional_wait_for_detected_H2=True,firmware_directory=plan['firmware_directory'],firmware_hex_sha256=plan['firmware_hex_sha256'],
    new_mcu_halt_or_firmware_operation=False,formal_group_count_unchanged=groups,formal_records_unchanged=records,
    next_diagnostic_reference_plan=str(next_path))
report=f"""# {point}：弱H2检出门限诊断

用户确认源H1/H2={plan['base_frequency_hz']/1000:g}/{2*plan['base_frequency_hz']/1000:g}kHz，{plan['components'][0]['amplitude_mVpp']:g}/{plan['components'][1]['amplitude_mVpp']:g}mVpp，0/359°；源50Ω/偏置0V、滤波器输入端51Ω、原链路/供电和前级偏置控制保持。参考为用户设置，不能由被门限筛选后的测量值反推源真值。

CSV：{csv_path.name}  
SHA256：{sha}

原始{len(rows)}条，基波有效{meta['usable_records']}条，符合本诊断模式/倍率/频率/槽位检查的基波记录{len(base_indices)}条。H2检出{len(detected)}条，缺失{len(missing)}条，无效基波记录{len(invalid)}条；检出比例{len(detected)/len(base_indices) if base_indices else 0:.6%}。未等待32个H2检出，不剔除缺失帧。完整逐条序号和类别见summary。

H1单分量记录的valid=1仅表示程序测到有效基波，不能当作原输入H1/H2完整测量。未使用槽全零只是协议填充值，缺失H2的幅相不可用，不把0°算通过。所有记录的饱和数/ADC错误分别为{summary['quality']['saturated_records']}/{summary['quality']['ADC_error_records']}。

"""
if condition and complete_H2_batch:
    report+=f"本批全部{len(rows)}条均检出H2，无缺失帧。H2峰值均值{condition['amplitude_frame_peak_mv']['mean']:.6f}mV、当前相对相位圆周均值{condition['phase_calibrated']['circular_mean_deg']:.6f}°、最大逐帧最短圆周误差{condition['phase_calibrated']['maximum_absolute_error_deg']:.6f}°；该批最大误差{'超过' if condition['phase_calibrated']['maximum_absolute_error_deg']>1 else '在'}1°{'以内' if condition['phase_calibrated']['maximum_absolute_error_deg']<=1 else ''}。统计覆盖本批所有记录，本点仍为预先声明的诊断，不增加正式覆盖或构成独立验收。\n\n"
elif condition:
    report+=f"仅检出子集的H2峰值均值{condition['amplitude_frame_peak_mv']['mean']:.6f}mV、当前相对相位圆周均值{condition['phase_calibrated']['circular_mean_deg']:.6f}°、最大最短圆周误差{condition['phase_calibrated']['maximum_absolute_error_deg']:.6f}°。样本数只有{len(detected)}，受检出条件筛选；即使该子集误差≤1°，也不能代表整批相位通过。单观测的0标准差不代表稳定性。\n\n"
else:
    report+="没有可用H2检出，相位及幅度条件统计为null，不填0、不作相位验收。\n\n"
report+=f"""ADC均值{linear['adc_mean_mv']['mean']:.6f}mV，交流RMS字段均值{linear['rms_frame_mv']['mean']:.6f}mV；后者在分量缺失时是当前算法报告值，不能当作完整双分量重建已正确。直流不计AC RMS。DMA软件丢块增加{summary['quality']['dma_overrun_delta']}，不是UART丢行；UART丢弃{meta['discarded_lines']}行。

本点在采集前已声明诊断角色，不参加主拟合、不增加正式配置；正式仍{groups}组{records}条。整批相位准确度未建立，无新的幅相参数写入或固件操作。

下一诊断点{next_plan['point_id']}：{next_change}；{next_settings}，其余谐波关、源偏置0V，接线/前级偏置/倍率保持。名义H2峰值{next_plan['minimum_harmonic_peak_reference_mv']:g}mV，采32个基波有效记录统计检出/缺失；尚未采集，不计正式覆盖。计划{next_path.name}。
"""
with report_path.open('x',encoding='utf-8',newline='\n') as f:f.write(report)
summary.update(report_path=str(report_path),report_sha256=hashlib.sha256(report_path.read_bytes()).hexdigest())
save(summary_path,summary,new=True)
meta.update(reference=plan,reference_status=summary['reference_status'],csv_sha256=sha,summary_path=str(summary_path),report_path=str(report_path),
    dataset_role=plan['dataset_role'],eligible_for_main_calibration_fit=False,formal_coverage_increment=0,
    base_valid_counter_note='Base-valid counter does not require H2. Actual H2 presence and missingness are stored separately.',
    H2_detected_records=len(detected),H2_missing_records=len(missing));save(meta_path,meta)
plan.update(status='measured_diagnostic',csv_path=str(csv_path),csv_sha256=sha,summary=str(summary_path),report=str(report_path),
    raw_records=len(rows),H2_detected_records=len(detected),H2_missing_records=len(missing),
    H2_detection_fraction=summary['quality']['H2_detection_fraction'],whole_batch_phase_accuracy_claimed=False)
save(plan_path,plan)
current_entries=[v for v in cov['diagnostic_plans'] if v['point']==point];assert len(current_entries)==1
current_entries[0].update(status='measured_diagnostic',summary=str(summary_path),raw_records=len(rows),H2_detected_records=len(detected),H2_missing_records=len(missing))
assert not any(v['point']==next_plan['point_id'] for v in cov['diagnostic_plans'])
cov['diagnostic_plans'].append(dict(point=next_plan['point_id'],reference_plan=str(next_path),status='awaiting_user_source_settings_confirmation',
    dataset_role=next_plan['dataset_role'],eligible_for_main_calibration_fit=False,formal_coverage_increment=0))
cov['weak_component_family'].setdefault('detection_diagnostics',[]).append(dict(point=point,summary=str(summary_path),
    source_H1_mVpp=plan['components'][0]['amplitude_mVpp'],source_H2_mVpp=plan['components'][1]['amplitude_mVpp'],base_frequency_hz=plan['base_frequency_hz'],
    raw_records=len(rows),H2_detected_records=len(detected),H2_missing_records=len(missing),eligible_for_main_calibration_fit=False,formal_coverage_increment=0))
cov['next_point']=dict(id=next_plan['point_id'],components=next_plan['components'],ideal_total_vpp_mv=next_plan['ideal_total_vpp_mv'],
    ideal_ac_rms_mv=next_plan['ideal_ac_rms_mv'],reference_plan=str(next_path),source_offset_v=0,external_interference=False,termination_ohm=51,
    termination_location='filter input',type='weak_H2_detection_diagnostic',status='awaiting_user_source_settings_confirmation',
    dataset_role=next_plan['dataset_role'],eligible_for_main_calibration_fit=False,formal_coverage_increment=0,preserve_front_end_bias_setting=True,
    analysis_mode='detection_completeness_including_missing_components')
cov['current_hardware_state'].update(point=point,source_components=plan['components'],observed_ADC_frame_mean_mv=linear['adc_mean_mv']['mean'],
    confirmation_basis='User source-setting acknowledgment, fixed-batch diagnostic retained all CAL rows; source truth is not reconstructed from detections.')
cov['status']=f"{point.split('_')[0]}检出门限诊断完成：H2检出{len(detected)}/{len(base_indices)}、缺失{len(missing)}。{phase_scope_note}不拟合/不计正式覆盖，仍{groups}组{records}条。下一{next_plan['point_id'].split('_')[0]}：{next_change}；{next_settings}。源偏置0V、前级偏置控制保持，幅相和独立验收尚未完成。"
assert (cov['frequency_family'],cov['voltage_family'],cov['phase_family']['completed_configurations'])==formal_before
save(cov_path,cov)
current_code=point.split('_')[0];next_code=next_plan['point_id'].split('_')[0]
done=f"{current_code}固定批次门限诊断已采原始{len(rows)}条、基波有效{meta['usable_records']}条；H2检出{len(detected)}条、缺失{len(missing)}条，全部缺失帧保留、不补零相位或记通过。{phase_scope_note}饱和/ADC错误记录数{summary['quality']['saturated_records']}/{summary['quality']['ADC_error_records']}，仅UART、无新固件操作；诊断不拟合、不计正式覆盖，仍{groups}组{records}条。报告docs/calibration16_records/{report_path.name}。"
following=f"下一诊断点{next_code}：{next_change}；{next_settings}，其余谐波关，源50Ω/偏置0V、前级偏置/滤波器输入端51Ω/接线/倍率1.0保持。用户确认后收32个基波有效CAL记录，保留所有原始行、统计H2检出/缺失，不等待32个H2检出；诊断不拟合、不计正式覆盖。分析脚本docs/calibration16_analyze_detection_point.py，不能用要求完整双分量的通用校准分析。计划docs/calibration16_records/{next_path.name}；当前未确认、未采集。"
for name in ('task.md','progress.md','handoff.md','calibration16_protocol.md'):
    path=ROOT/'docs'/name;lines=path.read_text(encoding='utf-8-sig').splitlines(keepends=True)
    hits=[i for i,v in enumerate(lines) if v.lstrip('- ').startswith('下一诊断点'+current_code+'：')];assert len(hits)==1
    i=hits[0];prefix='- ' if lines[i].startswith('- ') else '';lines[i]=prefix+done+'\n'+prefix+following+'\n'
    path.write_text(''.join(lines),encoding='utf-8',newline='\n')
print(json.dumps(dict(saved=True,point=point,csv_sha256=sha,raw_records=len(rows),qualified_base_records=len(base_indices),
    H2_detected=len(detected),H2_missing=len(missing),formal_groups=groups,formal_records=records,
    formal_increment=0,next_point=next_plan['point_id']),ensure_ascii=False,indent=2))

