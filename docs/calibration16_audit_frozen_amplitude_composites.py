"""以已保存CAL离线重建总Upp/RMS，审查冻结幅度模型；不拟合、不操作硬件。"""
from pathlib import Path
import csv
import hashlib
import json
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1]
RD=ROOT/'docs/calibration16_records'
OUT=RD/'amplitude_composite_audit_20261206'
FIT=RD/'amplitude_phase_refit_after_C111_20261206_180112_285639.json'
fit=json.loads(FIT.read_text(encoding='utf-8-sig'))
entries=[]
for item in fit['dataset_manifest']:
    path=Path(item['csv_path']);assert hashlib.sha256(path.read_bytes()).hexdigest()==item['csv_sha256']
    summary=json.loads(Path(item['summary_path']).read_text(encoding='utf-8-sig'))
    entries.append({'point_id':item['point_id'],'csv':path,'reference':summary['confirmed_reference'],'role':'original_training'})
for name in ['D116','D117','D117R','D118','D119','D120','D121']:
    result=json.loads((RD/'phase_window_frozen_C111_phase_candidate_20261206'/(name+'_runtime_result.json')).read_text())
    meta=json.loads(Path(result['metadata']).read_text(encoding='utf-8-sig'))
    entries.append({'point_id':name,'csv':Path(meta['cal_csv_path']),'reference':meta['reference'],'role':'diagnostic_not_fit'})
row_map=[]
with (OUT/'all_saved_CAL.bin').open('wb') as f:
    f.write(struct.pack('<I',len(entries)*32))
    for entry in entries:
        rows=list(csv.DictReader(entry['csv'].open(encoding='utf-8-sig',newline='')))
        rows=[r for r in rows if r['valid']=='1' and r['saturated_count']=='0' and r['adc_error_code']=='0']
        assert len(rows)==32
        for row in rows:
            count=int(row['component_count']);values=[count,float(row['fundamental_frame_hz'])]
            for i in range(5):
                values.extend([float(row[f'row{i}_harmonic_order']),float(row[f'row{i}_amplitude_raw_peak_mv']),
                               float(row[f'row{i}_phase_raw_rad']),float(row[f'row{i}_frequency_calibrated_hz'])])
            f.write(struct.pack('<22f',*values));row_map.append((entry,row))
outputs={}
for name,variant in [('current_amplitude_new_phase',0),('frozen_amplitude_new_phase',1)]:
    p=subprocess.run([str(OUT/'reconstruct_cal.exe'),str(OUT/'all_saved_CAL.bin'),str(variant)],
                     cwd=ROOT,text=True,capture_output=True)
    assert p.returncode==0,(p.returncode,p.stderr)
    outputs[name]=json.loads(p.stdout);assert len(outputs[name])==len(row_map)
    (OUT/(name+'_all_rows.json')).write_text(json.dumps(outputs[name],ensure_ascii=False),encoding='utf-8')
results=[]
for index,entry in enumerate(entries):
    ref=entry['reference'];vpp=ref.get('ideal_total_vpp_mv',ref.get('ideal_vpp_mv',ref.get('expected_input_vpp_mv')));rms=ref.get('ideal_ac_rms_mv',ref.get('expected_input_ac_rms_mv'))
    assert vpp is not None and rms is not None,(entry['point_id'],list(ref))
    result={'point_id':entry['point_id'],'role':entry['role'],'models':{}}
    for name,values in outputs.items():
        group=values[32*index:32*(index+1)]
        result['models'][name]={'vpp_max_error_mv':max(abs(r['vpp_mv']-vpp) for r in group),
                              'rms_max_error_mv':max(abs(r['rms_mv']-rms) for r in group)}
    results.append(result)
summary={'fit_sha256':hashlib.sha256(FIT.read_bytes()).hexdigest(),'fit_not_updated':True,
         'diagnostics_used_for_fitting':False,'original_training_configurations':98,
         'diagnostic_batches':7,'total_reconstructed_frames':len(row_map),
         'new_phase_macros_used_for_both_models':True,'frozen_amplitude_model':'frequency_cubic',
         'frozen_amplitude_coefficients':fit['models']['amplitude']['frequency_cubic']['coefficients'],
         'frame_acceptance_unchanged':True,'results':results,'flashed':False,
         'limitations':'离线按实际FFT重建函数和主机三角替身复核；历史单帧相位噪声仍影响总Upp，不代表新的实板窗口结果。'}
for name in outputs:
    subset=[r for r in results if r['role']=='original_training']
    summary[name]={
        'training_configurations_vpp_within_1mv':sum(r['models'][name]['vpp_max_error_mv']<=1. for r in subset),
        'training_max_vpp_error_mv':max(r['models'][name]['vpp_max_error_mv'] for r in subset),
        'training_max_rms_error_mv':max(r['models'][name]['rms_max_error_mv'] for r in subset)}
(OUT/'audit_result.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({k:v for k,v in summary.items() if k!='results'},ensure_ascii=False))
