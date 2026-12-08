"""D116～D125幅度候选的离线探索；不应用参数、不重记正式覆盖或独立验收。"""
from pathlib import Path
import csv
import hashlib
import json
import math
import statistics
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1]
RD=ROOT/'docs/calibration16_records'
WORK=RD/'phase_window_frozen_C111_phase_candidate_20261206'
OUT=RD/'amplitude_model_probe_after_D125_20261206'
OUT.mkdir(exist_ok=True)
legacy=(ROOT/'docs/calibration16_fit_initial_after_C070.py').read_text(encoding='utf-8-sig')
qr=legacy[legacy.index('def solve(X,y):'):legacy.index('\ndef fit(part,kind,name):')]
ns={'math':math};exec(compile(qr,'existing_reorthogonalized_QR','exec'),ns);solve=ns['solve']
groups={}
for name in ['D116','D117','D117R','D118','D119','D120','D121','D122','D123','D124','D125']:
    result=json.loads((WORK/(name+'_runtime_result.json')).read_text())
    meta=json.loads(Path(result['metadata']).read_text(encoding='utf-8-sig'))
    path=Path(meta['cal_csv_path']);rows=list(csv.DictReader(path.open(encoding='utf-8-sig',newline='')))
    assert len(rows)==32 and result['valid_windows']==32
    reference=meta['reference'];signature=tuple((c['order'],c['frequency_hz'],c['amplitude_mVpp'],c['relative_phase_deg']) for c in reference['components'])
    conf=groups.setdefault(signature,{'names':[],'rows':[],'reference':reference,'sources':[]})
    conf['names'].append(name);conf['rows'].extend(rows)
    conf['sources'].append({'csv':str(path),'sha256':hashlib.sha256(path.read_bytes()).hexdigest()})
configs=list(groups.values());assert len(configs)==10


def basis(model,f,a):
    x=f/500000.;w=1.-min(1.,max(0.,a/50.));z=min(1.,max(0.,a/125.))
    if model=='frequency_cubic':return [1.,x,x*x,x*x*x]
    if model=='existing_six':return [1.,x,x*x,x*x*x,x*w,x*x*w]
    if model=='weak_intercept_seven':return [1.,x,x*x,x*x*x,w,x*w,x*x*w]
    if model=='amplitude_linear_seven':return [1.,x,x*x,x*x*x,z,x*z,x*x*z]
    if model=='gain_cubic_offset_constant':return [1.,x,x*x,x*x*x,1./a]
    if model=='gain_quadratic_offset_linear':return [1.,x,x*x,1./a,x/a]
    if model=='gain_linear_offset_linear':return [1.,x,1./a,x/a]
    if model=='gain_quadratic_offset_quadratic':return [1.,x,x*x,1./a,x/a,x*x/a]
    raise ValueError(model)


def fit(configs,model):
    matrix=[];rhs=[]
    for conf in configs:
        weight=1/math.sqrt(len(conf['reference']['components']))
        for i,c in enumerate(conf['reference']['components']):
            amplitudes=[float(row[f'row{i}_amplitude_raw_peak_mv']) for row in conf['rows']]
            features=[basis(model,c['frequency_hz'],a) for a in amplitudes]
            matrix.append([weight*statistics.mean(a*b[j] for a,b in zip(amplitudes,features)) for j in range(len(features[0]))])
            rhs.append(weight*(c['amplitude_peak_mv']-statistics.mean(amplitudes)))
    return solve(matrix,rhs)


def predict(model,coef,f,a):
    gain=1+math.fsum(c*v for c,v in zip(coef,basis(model,f,a)))
    return a*gain,gain


def evaluate(conf,model,coef,tag):
    component_errors=[];gains=[];binary=OUT/(tag+'.bin')
    with binary.open('wb') as file:
        file.write(struct.pack('<I',len(conf['rows'])))
        for row in conf['rows']:
            values=[int(row['component_count']),float(row['fundamental_frame_hz'])]
            for i in range(5):
                if i<len(conf['reference']['components']):
                    c=conf['reference']['components'][i]
                    amplitude,gain=predict(model,coef,float(row[f'row{i}_frequency_calibrated_hz']),float(row[f'row{i}_amplitude_raw_peak_mv']))
                    gains.append(gain);component_errors.append(amplitude-c['amplitude_peak_mv'])
                else:amplitude=0.;c={'relative_phase_deg':0}
                values.extend([float(row[f'row{i}_harmonic_order']),float(row[f'row{i}_amplitude_raw_peak_mv']),
                    float(row[f'row{i}_phase_raw_rad']),float(row[f'row{i}_frequency_calibrated_hz']),amplitude,c['relative_phase_deg']])
            file.write(struct.pack('<32f',*values))
    # variant3只替换幅度为候选值，保留实际单帧相位并使用当前固件四项相位系数。
    exe=RD/'amplitude_composite_audit_20261206/reconstruct_error_decomposition.exe'
    result=subprocess.run([str(exe),str(binary),'3'],capture_output=True,text=True,cwd=ROOT)
    assert result.returncode==0,result.stderr
    reconstructed=json.loads(result.stdout)
    vpp=[r['vpp_mv']-conf['reference']['ideal_total_vpp_mv'] for r in reconstructed]
    rms=[r['rms_mv']-conf['reference']['ideal_ac_rms_mv'] for r in reconstructed]
    return {'configuration':conf['names'],'rows':len(conf['rows']),
            'component_peak_max_error_mv':max(map(abs,component_errors)),
            'vpp_max_error_mv':max(map(abs,vpp)),'rms_max_error_mv':max(map(abs,rms)),
            'gain_range':[min(gains),max(gains)],'all_voltage_criteria_pass':max(map(abs,component_errors+vpp+rms))<=1.}


models={}
for model in ['frequency_cubic','existing_six','weak_intercept_seven','amplitude_linear_seven',
              'gain_cubic_offset_constant','gain_quadratic_offset_linear',
              'gain_linear_offset_linear','gain_quadratic_offset_quadratic']:
    coef=fit(configs,model)
    training=[evaluate(c,model,coef,model+'_train_'+str(i)) for i,c in enumerate(configs)]
    held=[]
    for i,c in enumerate(configs):
        local=fit([other for j,other in enumerate(configs) if i!=j],model)
        held.append(evaluate(c,model,local,model+'_held_'+str(i)))
    models[model]={'coefficients_delta_gain':coef,'training':training,'leave_one_configuration_out':held,
        'training_all_pass':all(c['all_voltage_criteria_pass'] for c in training),
        'held_out_all_pass':all(c['all_voltage_criteria_pass'] for c in held),
        'training_max_vpp_error_mv':max(c['vpp_max_error_mv'] for c in training),
        'held_out_max_vpp_error_mv':max(c['vpp_max_error_mv'] for c in held)}
result={'purpose':'探索性幅度拟合与整组留出，不是正式C111模型更新或独立V验收',
        'current_diagnostic_data_used_for_exploratory_fitting':True,'formal_C_training_model_rewritten':False,
        'independent_validation':False,'V_points_used':False,'source_reference':'user acknowledged source settings',
        'physical_configurations':10,'batches':11,'rows':352,
        'repeat_grouping':'D117与D117R合并同一物理配置，整组配置等权；留出时两批同时移出',
        'production_parameters_changed':False,'flash_written':False,
        'manifest':[{'names':c['names'],'sources':c['sources'],'reference_components':c['reference']['components']} for c in configs],
        'models':models,'ready_for_application':any(m['training_all_pass'] and m['held_out_all_pass'] for m in models.values()),
        'limitations':'仅10个配置覆盖，不能据训练或留出均通过宣称全范围达标；还需目标构建、其他训练配置回归和独立实板验收。'}
(OUT/'exploratory_fit.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({'configurations':10,'batches':11,'models':{n:{k:v for k,v in m.items() if k not in ['training','leave_one_configuration_out']} for n,m in models.items()},'ready_for_application':result['ready_for_application'],'production_changed':False},ensure_ascii=False))
