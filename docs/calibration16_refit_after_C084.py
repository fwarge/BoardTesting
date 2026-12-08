"""Recompute amplitude/phase models through C084 using the established C070 method.
Creates a new analysis snapshot and labels actual training use; never changes firmware.
"""
from pathlib import Path
from datetime import datetime,timezone,timedelta
import csv,hashlib,json,math,statistics
ROOT=Path(r'D:\desktop\STM32\HAL\STM32F407VET6\BoardTesting')
RD=ROOT/'docs/calibration16_records'
legacy=ROOT/'docs/calibration16_fit_initial_after_C070.py'
source=legacy.read_text(encoding='utf-8-sig')
marker="if '--write-results' not in sys.argv:"
assert source.count(marker)==1
core=source.split(marker,1)[0]
assert core.count('int(match.group(1))>70:')==1
core=core.replace('int(match.group(1))>70:','int(match.group(1))>84:',1)
core=core.replace('Outside the fixed C070 analysis cutoff.','Outside the fixed C084 analysis cutoff.')
old_assert="assert len(configs)==64 and sum(len(c['rows']) for c in configs)==2048"
assert core.count(old_assert)==1
core=core.replace(old_assert,"assert len(configs)==78 and sum(len(c['rows']) for c in configs)==2496",1)
assert 'write_text(' not in core and ".open('w" not in core and ".open('x" not in core
namespace={'__name__':'calibration16_extended_fit_core','__file__':str(legacy)}
exec(compile(core,str(legacy)+'[read-only C084 cutoff adaptation]','exec'),namespace)
configs=namespace['configs'];models=namespace['models'];selection=namespace['selection']
intrinsic=namespace['intrinsic'];correlation=namespace['correlation'];baselines=namespace['baselines']
assert len(configs)==78 and sum(len(v['rows']) for v in configs)==2496
assert sum(len(v['groups'])*32 for v in configs)==9888
assert len(intrinsic)==231
now=datetime.now(timezone(timedelta(hours=8)));stamp=now.strftime('%Y%m%d_%H%M%S_%f')
json_path=RD/('amplitude_phase_refit_after_C084_'+stamp+'.json')
report_path=json_path.with_suffix('.md')
manifest=[];updates=[]
for conf in configs:
    path=Path(conf['summary_path']);before=path.read_bytes()
    assert hashlib.sha256(before).hexdigest()==conf['summary_sha256_before_fit']
    obj=json.loads(before.decode('utf-8-sig'))
    usage=obj.setdefault('fit_usage',{})
    for kind in ('amplitude','phase'):
        usage[kind+'_extended_fit_through_C084']=dict(report=str(json_path),model=selection[kind],
            source_configuration_role='training',offline=True,applied_to_firmware=False)
    obj['used_for_fitting']=True
    obj['fitting_status']='已参与截至C084的扩展幅相离线拟合；新参数未写入固件，逐帧1°和独立实板验收未完成。初始频率/幅相的历史角色按fit_usage各项分别保留。'
    after=(json.dumps(obj,ensure_ascii=False,indent=2,allow_nan=False)+'\n').encode('utf-8')
    updates.append((path,before,after))
    manifest.append(dict(point_id=conf['point_id'],csv_path=conf['csv_path'],csv_sha256=conf['csv_sha256'],
        summary_path=str(path),summary_sha256_before_fit=conf['summary_sha256_before_fit'],
        summary_sha256_at_usage_labeling=hashlib.sha256(after).hexdigest(),records=len(conf['rows']),
        source_signature=conf['source_signature'],components=conf['reference']['components'],
        firmware_directory=obj.get('firmware_directory'),firmware_hex_sha256=obj.get('firmware_hex_sha256')))
model_compact={kind:{name:{k:v for k,v in model.items() if k in ('coefficients','training','leave_one_configuration_out','leave_one_base_frequency_out','configuration_equalized_loco_rmse')}
    for name,model in candidates.items()} for kind,candidates in models.items()}
failure_count=sum(v['constant_correction_cannot_meet_1deg'] for v in intrinsic)
state=dict(cutoff='C084',stage='extended_offline_amplitude_phase_refit',training_configurations=78,training_frames=2496,
    amplitude_observations=9888,non_H1_phase_observations=7392,formal_groups_including_repeats=82,formal_records=2624,
    selection=selection,models=models,baselines=baselines,dataset_manifest=manifest,excluded=namespace['excluded'],
    constant_offset_bounds=intrinsic,correlation_diagnostics=correlation,
    constant_offset_failure_batches=failure_count,total_non_H1_batches=231,
    applied_to_firmware=False,firmware_modified=False,independent_acceptance=False,
    methodology='Reuse established C070 model bases/QR/configuration-equal weights, adapt only fixed cutoff and expected cohort size. Whole-configuration LOCO and whole-base-frequency holdout; selection uses LOCO and is not nested/independent acceptance.',
    model_definitions=dict(amplitude='A_corrected=A_raw*(1+sum(coeff*basis)); frequency_cubic basis1,x,x^2,x^3 with x=f/500000.',
        phase='theta_corrected=wrap(theta_raw-(h(n*f1)-n*h(f1))); coupled_quartic powers0,2,3,4. Coefficients in degrees.'),
    source_roles_note='C010 remains held out only from the old initial frequency fit; it is a training configuration for these amplitude/phase fits. Same-configuration C009R2 and four360deg repeats are excluded. Superseded originals and diagnostic/no-reference records stay excluded.',
    firmware_lineage_note='Per-batch current-calibrated baselines reflect recorded firmware. C083/C084 use the frequency-output repair; raw multiple-tone fitting is unchanged by that one-site output assignment. This is not a single-image independent firmware acceptance.',
    limits=['No final target firmware update or independent real-board acceptance.',
        'This analysis evaluates component amplitude and relative phase; composite Vpp/AC RMS reconstruction of new model outputs is not evaluated here.',
        'Fixed-coefficient phase correction cannot remove batch covering-arc half-width above1degree.',
        'Acknowledged source settings remain the reference; no new full-band transfer reference or independent DMM measurement is assumed.'],
    source_reproduction_script=str(Path(__file__).resolve()),legacy_method_source=str(legacy),
    legacy_method_source_sha256=hashlib.sha256(legacy.read_bytes()).hexdigest(),
    legacy_adaptation=dict(cutoff_changed_from='C070',cutoff_changed_to='C084',expected_configuration_count=78,expected_frame_count=2496),
    created_at_china_standard_time=now.isoformat(),report=str(report_path))
lines=['# 截至C084的扩展幅相离线拟合','',
    '正式采集82组2624条（含4组0°/360°物理重复）；本轮采用78个不同源配置2496帧，9888个分量幅度观测、7392个非H1相对相位观测。源直流偏置0V，前级偏置控制保持，ADC直流单独记录，不计AC RMS。','',
    '复用C070初拟合的模型基函数、配置等权和QR求解方法，只扩展截止点和核对样本数量。模型选择使用整配置留一结果，没有嵌套交叉验证；该结果不是独立验收。每一模型都按完整帧最大误差评价，不用均值或显示平滑替代1°目标。','',
    '| 类型/模型 | 配置等权LOCO RMSE | 训练最大误差 | LOCO最大误差 | 单位 |',
    '| --- | ---: | ---: | ---: | --- |']
for kind,candidates in models.items():
    for name,model in candidates.items():
        lines.append(f'| {kind}/{name}'+('（初选）' if selection[kind]==name else '')+f" | {model['configuration_equalized_loco_rmse']:.6f} | {model['training']['maximum_absolute_error']:.6f} | {model['leave_one_configuration_out']['maximum_absolute_error']:.6f} | "+('峰值mV' if kind=='amplitude' else '°')+' |')
lines+=['',f'幅度初选：{selection["amplitude"]}，系数{models["amplitude"][selection["amplitude"]]["coefficients"]}。',
    '',f'相位初选：{selection["phase"]}，系数{models["phase"][selection["phase"]]["coefficients"]}（度）。',
    '',f'{failure_count}/231个非H1批次的最小圆周覆盖弧半宽仍大于1°，即使逐批选择最优固定偏移，也无法让该批全部32条满足1°。这不证明唯一物理原因，但说明只更新固定系数不能完成当前目标。',
    '', 'C083/C084的低/高幅31.25/500kHz频率检查均通过500Hz；这与幅相是否通过分别记录。原始幅相联合拟合路径没有因最终频率输出修正而改变，当前校准后的历史基线包含不同固件记录，不当作单一固件统一验收。',
    '', 'C010仅对旧频率初拟合留出，本轮幅相继续作训练；C009R2同配置重复、四个360°重复、被替代原批和诊断记录均排除。独立验证配置继续留出。',
    '', '本轮未应用新参数、未修改或烧录固件；未重建新模型的合成Vpp/AC RMS。完整模型、整组/整基频留出误差、逐批固定相位误差下界和训练清单在同名JSON中。',
    '', '| 固定相位补偿后误差下界较大的批次 | 谐波 | 下界/° |','| --- | ---: | ---: |']
for row in sorted(intrinsic,key=lambda v:v['best_constant_offset_max_error_lower_bound_deg'],reverse=True)[:10]:
    lines.append(f"| {row['point_id']} | H{row['harmonic_order']} | {row['best_constant_offset_max_error_lower_bound_deg']:.6f} |")
lines+=['',f'复现脚本：{Path(__file__).resolve()}；旧方法脚本{legacy}，以只读前缀执行，参数改动有固定字符串/队列数量断言。',
    '', 'summary哈希是拟合快照和使用标记写入时的指纹，后续合法进度更新可能改变JSON；原始CSV及其SHA256作为数据依据保持。',
    '']
report='\n'.join(lines)
state['artifact_sha256']=dict(report_markdown=hashlib.sha256(report.encode('utf-8')).hexdigest(),
    reproduction_script=hashlib.sha256(Path(__file__).read_bytes()).hexdigest())
for p,before,after in updates:assert p.read_bytes()==before and p.resolve().is_relative_to(ROOT.resolve())
with report_path.open('x',encoding='utf-8',newline='\n') as f:f.write(report)
with json_path.open('x',encoding='utf-8') as f:json.dump(state,f,ensure_ascii=False,indent=2,allow_nan=False);f.write('\n')
for p,before,after in updates:
    with p.open('r+b') as f:
        assert f.read()==before;f.seek(0);f.write(after);f.truncate()
cov_path=RD/'coverage_plan.json';cov=json.loads(cov_path.read_text(encoding='utf-8-sig'))
assert cov['next_point']['id']=='C085_CONV_H1_H2_F200K_WEAK_H2_6MVPP_PHASE359'
cov['extended_amplitude_phase_fit']=dict(report=str(json_path),markdown_report=str(report_path),reproduction_script=str(Path(__file__).resolve()),
    cutoff='C084',training_configurations=78,training_frames=2496,selected_models=selection,applied_to_firmware=False,
    independent_acceptance_completed=False,constant_offset_failure_batches=failure_count,total_non_H1_batches=231)
cov['status']='截至C084扩展幅相离线拟合完成：78配置2496帧，正式82组2624条；新参数未写入，逐帧1deg和独立验收仍未完成。H16低高幅端点频率均通过。下一点C085为200/400kHz弱H2，源200/6mVpp、0/359deg，源偏置0V/前级偏置控制保持。'
cov_path.write_text(json.dumps(cov,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
note=f'截至C084扩展幅相离线拟合已完成：78个不同源配置2496帧（正式82组2624条，含4组物理重复），幅度初选{selection["amplitude"]}、相位初选{selection["phase"]}；{failure_count}/231个非H1批次固定偏移误差下界>1°，仅固定系数不能完成逐帧1°。新参数未写入固件，独立实板验收未完成。报告docs/calibration16_records/{report_path.name}；机器数据同名JSON，复现脚本docs/{Path(__file__).name}；保留C070初拟合及参数专属历史角色。'
for name in ('task.md','progress.md','handoff.md','calibration16_protocol.md'):
    p=ROOT/'docs'/name;lines=p.read_text(encoding='utf-8-sig').splitlines(keepends=True)
    hits=[i for i,v in enumerate(lines) if v.lstrip('- ').startswith('下一正式点C085')];assert len(hits)==1
    i=hits[0];prefix='- ' if lines[i].startswith('- ') else '';lines[i]=prefix+note+'\n'+lines[i]
    p.write_text(''.join(lines),encoding='utf-8',newline='\n')
print(json.dumps(dict(report_json=str(json_path),report_markdown=str(report_path),selection=selection,training_configurations=78,training_frames=2496,
    amplitude_loco=models['amplitude'][selection['amplitude']]['leave_one_configuration_out'],
    phase_loco=models['phase'][selection['phase']]['leave_one_configuration_out'],
    constant_offset_failure_batches=failure_count,total_non_H1_batches=231,new_coefficients_applied=False),ensure_ascii=False,indent=2))
