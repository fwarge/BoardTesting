"""联合分量/总Upp/RMS离线目标，检查只拟合分量产生的偏差；不应用固件。"""
from pathlib import Path
import json
import math
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'docs/calibration16_probe_current_amplitude_models.py').read_text()
scope={'__file__':str(ROOT/'docs/calibration16_probe_current_amplitude_models.py'),'__name__':'probe_core_only'}
exec(compile(source.split('\nmodels={}')[0],'current_voltage_probe_core','exec'),scope)
configs=scope['configs'];basis=scope['basis'];fit=scope['fit'];solve=scope['solve'];predict=scope['predict']
OUT=scope['OUT'];RD=scope['RD'];exe=RD/'amplitude_composite_audit_20261206/reconstruct_error_decomposition.exe'
calls=0


def residuals(part,model,coef):
    global calls
    calls+=1;path=OUT/'joint_voltage_work.bin';linear=[];entries=[]
    count=sum(len(c['rows']) for c in part)
    with path.open('wb') as file:
        file.write(struct.pack('<I',count))
        for conf in part:
            n=len(conf['reference']['components']);weight=1/math.sqrt(len(conf['rows'])*(n+2))
            for row in conf['rows']:
                values=[int(row['component_count']),float(row['fundamental_frame_hz'])]
                for i in range(5):
                    if i<n:
                        c=conf['reference']['components'][i]
                        amplitude,gain=predict(model,coef,float(row[f'row{i}_frequency_calibrated_hz']),float(row[f'row{i}_amplitude_raw_peak_mv']))
                        linear.append((amplitude-c['amplitude_peak_mv'],weight,conf['names'],'peak'))
                    else:amplitude=0;c={'relative_phase_deg':0}
                    values.extend([float(row[f'row{i}_harmonic_order']),float(row[f'row{i}_amplitude_raw_peak_mv']),
                        float(row[f'row{i}_phase_raw_rad']),float(row[f'row{i}_frequency_calibrated_hz']),amplitude,c['relative_phase_deg']])
                file.write(struct.pack('<32f',*values));entries.append((conf,weight))
    result=subprocess.run([str(exe),str(path),'3'],capture_output=True,text=True,cwd=ROOT)
    assert result.returncode==0,result.stderr
    rows=json.loads(result.stdout)
    for row,(conf,weight) in zip(rows,entries):
        linear.append((row['vpp_mv']-conf['reference']['ideal_total_vpp_mv'],weight,conf['names'],'vpp'))
        linear.append((row['rms_mv']-conf['reference']['ideal_ac_rms_mv'],weight,conf['names'],'rms'))
    return linear


def optimize(part,model):
    coef=fit(part,model);history=[]
    for iteration in range(8):
        current=residuals(part,model,coef);errors=[r[0] for r in current]
        power=2 if iteration<2 else 6
        scale=max(max(map(abs,errors)),.1)
        weights=[r[1]*(.1+abs(r[0])/scale)**((power-2)/2) for r in current]
        columns=[];epsilon=.001
        for j in range(len(coef)):
            perturbed=coef.copy();perturbed[j]+=epsilon
            values=residuals(part,model,perturbed)
            columns.append([(v[0]-r[0])/epsilon for r,v in zip(current,values)])
        matrix=[[weights[i]*col[i] for col in columns] for i in range(len(current))]
        step=solve(matrix,[-w*e for w,e in zip(weights,errors)])
        score=lambda rows:sum((r[1]**2)*abs(r[0])**power for r in rows)
        old_score=score(current);accepted=False
        for fraction in [1.,.5,.25,.125,.0625,.03125]:
            candidate=[c+fraction*s for c,s in zip(coef,step)]
            values=residuals(part,model,candidate)
            if score(values)<old_score:
                coef=candidate;accepted=True;break
        history.append({'iteration':iteration,'objective_power':power,'max_error_mv':max(map(abs,errors)),'step_accepted':accepted})
        if not accepted and iteration>=3:break
    rows=residuals(part,model,coef)
    return coef,history,rows


def summarize(rows):
    return {'max_voltage_error_mv':max(abs(r[0]) for r in rows),
            'all_within_1mv':all(abs(r[0])<=1 for r in rows),
            'max_by_type':{name:max(abs(r[0]) for r in rows if r[3]==name) for name in ['peak','vpp','rms']}}


models={}
for model in ['frequency_cubic','gain_linear_offset_linear']:
    coef,history,rows=optimize(configs,model)
    held=[]
    for i,conf in enumerate(configs):
        local,_,_=optimize([c for j,c in enumerate(configs) if i!=j],model)
        held.append({'configuration':conf['names'],**summarize(residuals([conf],model,local))})
    models[model]={'coefficients':coef,'history':history,'training':summarize(rows),
                   'leave_one_configuration_out':held,
                   'held_out_max_voltage_error_mv':max(r['max_voltage_error_mv'] for r in held),
                   'held_out_all_within_1mv':all(r['all_within_1mv'] for r in held)}
    print(json.dumps({'completed_model':model,'training':summarize(rows),'held_out_max':models[model]['held_out_max_voltage_error_mv']},ensure_ascii=False),flush=True)
result={'study':'联合单帧电压目标的探索性离线优化','models':models,'reconstruction_calls':calls,
        'diagnostics_used_for_exploratory_fit':True,'no_V_data_used':True,
        'production_code_changed':False,'flash_written':False,'historical_pass_status_changed':False,
        'amplitude_acceptance_window_unchanged':True,
        'ready_for_application':any(m['training']['all_within_1mv'] and m['held_out_all_within_1mv'] for m in models.values())}
(OUT/'joint_voltage_objective.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({'ready_for_application':result['ready_for_application'],'calls':calls,'production_changed':False}))
