"""Live UART feedback for the C075 H16 per-frame phase error.
Keeps all raw records; this diagnostic never increments formal coverage.
"""
import argparse,csv,hashlib,json,math,subprocess,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parent.parent
RD=ROOT/'docs'/'calibration16_records'
parser=argparse.ArgumentParser()
parser.add_argument('--port',default='COM14')
parser.add_argument('--frames',type=int,default=8)
args=parser.parse_args()
assert 1<=args.frames<=32
point='C075_CONV_H1_H2_H5_H9_H16_F30K_MIXED_LOW'
plan_path=RD/(point+'_reference_plan.json')
plan=json.loads(plan_path.read_text(encoding='utf-8-sig'))
assert plan['status']=='measured' and plan['source_settings_confirmed']
assert [c['order'] for c in plan['components']]==[1,2,5,9,16]
assert [c['amplitude_mVpp'] for c in plan['components']]==[29,17,12,9,8]
cmd=['powershell.exe','-NoProfile','-File',str(ROOT/'docs'/'calibration16_capture.ps1'),'-PointId','D075_PHASE_LOOP','-Port',args.port,'-FrameCount',str(args.frames),'-TimeoutSeconds','30']
captured=subprocess.run(cmd,capture_output=True,text=True,encoding='utf-8-sig',timeout=40)
if captured.returncode:
    print(captured.stdout);print(captured.stderr,file=sys.stderr)
    raise SystemExit(captured.returncode)
receipt=json.loads(captured.stdout)
path=Path(receipt['csv_path'])
with path.open(encoding='utf-8-sig',newline='') as f:
    reader=csv.DictReader(f);rows=list(reader)
    assert len(reader.fieldnames)==76
qualified=[]
for index,row in enumerate(rows,1):
    n={k:float(v) for k,v in row.items() if k!='record_type'}
    if row['record_type']!='CAL' or n['schema_version']!=2 or n['mode']!=1:continue
    if n['input_load_factor']!=1 or n['voltage_scale']!=1 or n['valid']!=1:continue
    if n['saturated_count'] or n['adc_error_code'] or n['component_count']!=5:continue
    if [n[f'row{i}_harmonic_order'] for i in range(5)]!=[1,2,5,9,16]:continue
    if abs(n['fundamental_raw_hz']-30000)>150:continue
    qualified.append((index,n))
assert len(qualified)==args.frames, 'Unexpected source state or missing components; keep diagnostic raw data.'
errors=[(row['row4_relative_phase_calibrated_deg']-315+180)%360-180 for _,row in qualified]
maximum=max(map(abs,errors));passed=maximum<=1
result={'test':'live_C075_H16_single_frame_phase_error','source_point':point,'reference_plan':str(plan_path),'frames':len(qualified),'maximum_absolute_phase_error_deg':maximum,'limit_deg':1,'pass':passed,'errors_deg':errors,'csv_path':str(path),'csv_sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'dataset_role':'diagnostic_feedback_only','eligible_for_main_calibration_fit':False,'formal_coverage_increment':0,'note':'Same acknowledged C075 source settings. This small diagnostic loop is not a32-frame acceptance batch.'}
out=path.with_name(path.stem+'_phase_feedback.json')
with out.open('x',encoding='utf-8') as f:json.dump(result,f,ensure_ascii=False,indent=2);f.write('\n')
metadata_path=path.with_suffix('.json');metadata=json.loads(metadata_path.read_text(encoding='utf-8-sig'))
metadata.update({'source_reference_point':point,'reference':plan,'dataset_role':'diagnostic_feedback_only','eligible_for_main_calibration_fit':False,'formal_coverage_increment':0,'csv_sha256':result['csv_sha256'],'phase_feedback_path':str(out)})
metadata_path.write_text(json.dumps(metadata,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps({'verdict':'PASS' if passed else 'FAIL','H16_maximum_absolute_phase_error_deg':maximum,'limit_deg':1,'qualified_frames':len(qualified),'feedback_json':str(out)},ensure_ascii=False,indent=2))
raise SystemExit(0 if passed else 1)

