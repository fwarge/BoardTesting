"""仅主机验证；不访问串口/SWD、不下载依赖、不烧录。"""
from pathlib import Path
import hashlib
import json
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'docs/calibration16_records/phase_window_component_major_candidate_20261206'
OLD = ROOT / 'docs/calibration16_records/frequency_grid_candidate_after_C082_20261206_143721_968480'
STUB = ROOT / 'EIDE/build/BoardTesting/frequency_initial_20261204_232640/native_tests'
GCC = r'E:\mingw64\bin\gcc.exe'
BASE = [GCC, '-B', 'E:/mingw64/bin/', '-std=c99', '-O2', '-ffp-contract=off',
        '-fno-fast-math', '-I', str(STUB), '-I', str(ROOT/'FFT')]
commands = []


def run(args):
    result = subprocess.run(list(map(str, args)), cwd=ROOT, text=True,
                            capture_output=True, errors='replace')
    commands.append({'command': list(map(str, args)), 'returncode': result.returncode,
                     'stdout': result.stdout, 'stderr': result.stderr})
    if result.returncode:
        raise RuntimeError(commands[-1])
    return result.stdout


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


for name in ('host_phase_window_probe', 'host_phase_window_tests', 'host_phase_window_numeric'):
    run(BASE + [OUT/(name+'.c'), '-o', OUT/(name+'.exe'), '-lm'])
tests = json.loads(run([OUT/'host_phase_window_tests.exe']))
numeric = json.loads(run([OUT/'host_phase_window_numeric.exe']))
manifest_path = ROOT/'docs/calibration16_records/diagnosis_after_C111/D113_raw_32frame_manifest.json'
frames = json.loads(manifest_path.read_text(encoding='utf-8-sig'))['frames']
rows = []
for frame in frames:
    path = Path(frame['binary_path'])
    assert sha(path) == frame['sha256']
    rows.append(json.loads(run([OUT/'host_phase_window_probe.exe', path])))
replay = {
    'manifest_sha256': sha(manifest_path), 'frames': len(rows),
    'state_bytes': rows[0]['state_bytes'], 'result_bytes': rows[0]['result_bytes'],
    'max_phase_difference_deg': max(abs(c['phase_difference_deg']) for r in rows for c in r['components']),
    'max_minus_double_phase_deg': max(abs(c['minus_double_phase_deg']) for r in rows for c in r['components']),
    'max_amplitude_difference_mv': max(abs(c['amplitude_difference_mv']) for r in rows for c in r['components']),
    'residual_range_mv': [min(r['residual_mv'] for r in rows), max(r['residual_mv'] for r in rows)],
    'rows': rows, 'formal_acceptance': False,
    'note': '32个不连续历史诊断块仅作数值回放，不拼接或复制成256块真实测量窗口。',
}
assert replay['max_phase_difference_deg'] < .02
assert replay['max_minus_double_phase_deg'] < .02
(OUT/'D113_cached_gram_comparison32.json').write_text(json.dumps(replay, ensure_ascii=False, indent=2), encoding='utf-8')

# 原有完整FFT的58组常规/抗干扰回归必须与本次变更前一致。
probe = OLD/'frequency_output_host_probe.c'
backup = ROOT/'docs/backups/phase_window_20261206_185122/FFT/FFT.c'
for label, source in [('baseline', backup), ('candidate', ROOT/'FFT/FFT.c')]:
    command = BASE + ['-DGRID_SOURCE="'+source.as_posix()+'"', probe, '-lm', '-o', OUT/(label+'_full_fft.exe')]
    run(command)
cases = json.loads((OLD/'host_frequency_regression_v2.json').read_text(encoding='utf-8-sig'))['cases']
regression = []
for case in cases:
    args = [case['fundamental_reference_hz'], case['mode'], len(case['source_components_peak_mv']),
            case['start_phase_rad'], case['injected_noise_rms_mv'], case['quantization_step_mv']]
    for component in case['source_components_peak_mv']:
        args.extend(component)
    results = [json.loads(run([OUT/(label+'_full_fft.exe')]+args)) for label in ('baseline', 'candidate')]
    assert results[0] == results[1], case['name']
    regression.append({'name':case['name'], 'mode':case['mode'], 'identical':True})
(OUT/'full_fft_regression.json').write_text(json.dumps(regression,ensure_ascii=False,indent=2),encoding='utf-8')
summary = {
    'host_tests': tests, 'synthetic_numeric': numeric, 'raw_replay_frames': len(rows),
    'cached_vs_original_max_deg': replay['max_phase_difference_deg'],
    'cached_vs_double_max_deg': replay['max_minus_double_phase_deg'],
    'full_fft_regression_cases':len(regression), 'all_full_fft_outputs_identical':True,
    'source_hashes': {p:sha(ROOT/p) for p in ('FFT/FFT.c','FFT/FFT.h','Core/Src/main.c')},
    'no_board_timing_claim':True, 'no_real_window_accuracy_claim':True,
    'candidate_variant':'component_major_projection_same_estimator',
    'flash_written':False,
}
(OUT/'host_verification.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
(OUT/'host_commands.json').write_text(json.dumps(commands,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(summary,ensure_ascii=False))
