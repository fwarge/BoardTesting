"""复核已冻结相位系数；不拟合D115、不访问硬件、不修改生产头文件。"""
from pathlib import Path
import csv
import hashlib
import json
import math
import re
import struct
import subprocess

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'docs/calibration16_records/phase_window_frozen_C111_phase_candidate_20261206'
STUB=ROOT/'EIDE/build/BoardTesting/frequency_initial_20261204_232640/native_tests'
GCC=[r'E:\mingw64\bin\gcc.exe','-B','E:/mingw64/bin/','-std=c99','-O2','-ffp-contract=off','-fno-fast-math','-I',str(STUB),'-I',str(ROOT/'FFT')]
commands=[]
def run(args):
    p=subprocess.run(list(map(str,args)),cwd=ROOT,text=True,capture_output=True,errors='replace')
    commands.append({'command':list(map(str,args)),'exit_code':p.returncode,'stdout':p.stdout,'stderr':p.stderr})
    if p.returncode:raise RuntimeError(commands[-1])
    return p.stdout
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def wrap(x):return (x+180.)%360.-180.
proposal=json.loads((OUT/'proposal.json').read_text())
assert sha(Path(proposal['frozen_fit']))==proposal['frozen_fit_sha256']
for name in ['host_phase_window_tests','host_phase_window_numeric','host_phase_window_probe']:
    run(GCC+[OUT/(name+'.c'),'-o',OUT/(name+'.exe'),'-lm'])
state=json.loads(run([OUT/'host_phase_window_tests.exe']))
numeric=json.loads(run([OUT/'host_phase_window_numeric.exe']))
manifest_path=ROOT/'docs/calibration16_records/diagnosis_after_C111/D113_raw_32frame_manifest.json'
frames=json.loads(manifest_path.read_text(encoding='utf-8-sig'))['frames'];replay=[]
for frame in frames:
    assert sha(Path(frame['binary_path']))==frame['sha256']
    replay.append(json.loads(run([OUT/'host_phase_window_probe.exe',frame['binary_path']])))
assert max(abs(c['minus_double_phase_deg']) for r in replay for c in r['components'])<.02

old_header=(OUT/'baseline/FFT.h').read_text();new_header=(OUT/'FFT.h').read_text()
def defs(text):return {m.group(1):float(m.group(2)) for m in re.finditer(r'^#define (FFT_CONVENTIONAL_PHASE_CAL_C[0234])\s+\(([-+0-9.eE]+)f\)',text,re.M)}
old_coefs=defs(old_header);new_coefs=defs(new_header)
assert len(old_coefs)==len(new_coefs)==4
assert re.sub(r'^#define FFT_CONVENTIONAL_PHASE_CAL_C[0234].*$', '',old_header,flags=re.M)==re.sub(r'^#define FFT_CONVENTIONAL_PHASE_CAL_C[0234].*$','',new_header,flags=re.M)
def polynomial(coeff,f):
    x=f/500000.;return sum(value*x**int(name[-1]) for name,value in coeff.items())*180./math.pi

probe=ROOT/'docs/calibration16_records/frequency_grid_candidate_after_C082_20261206_143721_968480/frequency_output_host_probe.c'
for name,source in [('baseline',OUT/'baseline/FFT.c'),('candidate',OUT/'FFT.c')]:
    run(GCC+['-DGRID_SOURCE="'+source.as_posix()+'"',probe,'-lm','-o',OUT/(name+'_full_fft.exe')])
cases=json.loads((probe.parent/'host_frequency_regression_v2.json').read_text())['cases'];regression=[]
for case in cases:
    args=[case['fundamental_reference_hz'],case['mode'],len(case['source_components_peak_mv']),case['start_phase_rad'],case['injected_noise_rms_mv'],case['quantization_step_mv']]
    for comp in case['source_components_peak_mv']:args.extend(comp)
    old=json.loads(run([OUT/'baseline_full_fft.exe']+args));new=json.loads(run([OUT/'candidate_full_fft.exe']+args))
    if case['mode']==2:
        assert old==new;regression.append({'name':case['name'],'anti_all_outputs_identical':True});continue
    maximum=0
    for a,b in zip(old['components'],new['components']):
        h=a['order'];f=a['frequency_output_hz'];f1=old['fundamental_output_hz']
        prediction=a['phase_frame_deg']-(polynomial(new_coefs,f)-h*polynomial(new_coefs,f1))+(polynomial(old_coefs,f)-h*polynomial(old_coefs,f1))
        maximum=max(maximum,abs(wrap(b['phase_frame_deg']-prediction)))
        a.pop('phase_frame_deg');b.pop('phase_frame_deg')
    assert old==new and maximum<.003,case['name']
    regression.append({'name':case['name'],'frequency_amplitude_unchanged':True,'phase_formula_max_delta_deg':maximum})

metadata=json.loads((ROOT/'docs/calibration16_records/D115_COMPONENT_MAJOR_CANDIDATE_C082_20261206_194636_490.json').read_text(encoding='utf-8-sig'))
reference=metadata['reference'];calrows=list(csv.DictReader(Path(metadata['cal_csv_path']).open(encoding='utf-8-sig',newline='')))
binary=OUT/'D115_saved_CAL_components.bin'
with binary.open('wb') as f:
    for row in calrows:
        fields=[]
        for i in range(5):fields.extend([int(row[f'row{i}_harmonic_order']),float(row[f'row{i}_amplitude_frame_peak_mv']),float(row[f'row{i}_phase_raw_rad']),float(row[f'row{i}_frequency_calibrated_hz'])])
        f.write(struct.pack('<20f',*fields))
reconstructed={}
for name,source in [('baseline',OUT/'baseline/FFT.c'),('candidate',OUT/'FFT.c')]:
    run(GCC+['-DPHASE_SOURCE="'+source.as_posix()+'"',OUT/'host_reconstruct_saved_CAL.c','-lm','-o',OUT/(name+'_reconstruct.exe')])
    reconstructed[name]=json.loads(run([OUT/(name+'_reconstruct.exe'),binary,'0']))
assert len(reconstructed['candidate'])==32
assert all(a['rms_mv']==b['rms_mv'] for a,b in zip(reconstructed['baseline'],reconstructed['candidate']))
reconstruction={
    'new_vpp_max_error_mv':max(abs(r['vpp_mv']-reference['ideal_total_vpp_mv']) for r in reconstructed['candidate']),
    'new_rms_max_error_mv':max(abs(r['rms_mv']-reference['ideal_ac_rms_mv']) for r in reconstructed['candidate']),
    'rms_bit_identical_between_models':True,
    'new_vs_old_vpp_max_change_mv':max(abs(a['vpp_mv']-b['vpp_mv']) for a,b in zip(reconstructed['baseline'],reconstructed['candidate'])),
    'host_original_vs_board_vpp_max_delta_mv':max(abs(r['vpp_mv']-float(row['vpp_frame_mv'])) for r,row in zip(reconstructed['baseline'],calrows)),
    'rows':reconstructed,
}
(OUT/'D115_composite_reconstruction_evaluation.json').write_text(json.dumps(reconstruction,ensure_ascii=False,indent=2),encoding='utf-8')
result={'state_tests':state,'synthetic_numeric':numeric,'raw_replay_frames':32,'full_fft_cases':58,'anti_identical_cases':7,
        'normal_frequency_amplitude_unchanged':True,'phase_formula_verified':True,
        'composite_reconstruction':{k:v for k,v in reconstruction.items() if k!='rows'},
        'candidate_fft_sha256':sha(OUT/'FFT.c'),'candidate_header_sha256':sha(OUT/'FFT.h'),
        'production_header_unchanged':sha(ROOT/'FFT/FFT.h')==sha(OUT/'baseline/FFT.h'),
        'new_data_used_to_fit':False,'flash_written':False,'global_accuracy_pass_claim':False}
(OUT/'host_verification.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
(OUT/'full_fft_regression.json').write_text(json.dumps(regression,ensure_ascii=False,indent=2),encoding='utf-8')
(OUT/'host_commands.json').write_text(json.dumps(commands,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(result,ensure_ascii=False))
