"""Prepare or execute a bounded, explicitly approved XV-Link ADC snapshot.
Default execution prints a plan and does not start OpenOCD.
"""
import argparse,hashlib,json,math,os,re,struct,subprocess,sys
from datetime import datetime,timezone,timedelta
from pathlib import Path

ROOT=Path(__file__).resolve().parent.parent
RD=ROOT/'docs'/'calibration16_records'
WORK=RD/'diagnosis_after_C111'
BUILD=ROOT/'EIDE'/'build'/'BoardTesting'/'frequency_output_20261206_144716'
OPENOCD=Path(r'C:\Users\23077\.eide\tools\openocd_7a1adfbec_mingw32\bin\openocd.exe')
SCRIPTS=OPENOCD.parent.parent/'share'/'openocd'/'scripts'
TCL=ROOT/'docs'/'calibration16_snapshot_adc.tcl'
parser=argparse.ArgumentParser()
parser.add_argument('--execute',action='store_true')
parser.add_argument('--user-approved-pause',action='store_true')
parser.add_argument('--frames',type=int,default=3)
parser.add_argument('--reference-plan',type=Path)
args=parser.parse_args()
assert 1<=args.frames<=3
source_plan_path=args.reference_plan or RD/'D113_CONV_C082_WEAK_H1_PHASE_DIAGNOSTIC_reference_plan.json'
source_plan=json.loads(source_plan_path.read_text(encoding='utf-8-sig'))
symbols={'CurrentMeasurementMode':0x20000000,'ADCs_ActiveBlock':0x2000000c,'ADCs_ConvData_Ready':0x2000000d,'ADCs_BufferState':0x2000000f,'ADCs_ConvCpltData_Buf':0x20000014,'ADCs_SampleRate_Hz':0x2000001c,'ADCs_BlockSequence':0x2000002c,'ADCs_BlockTimestampCycles':0x20000030,'ADCs_ErrorCode':0x20000038,'ADCs_Frame_Buf':0x10000000}
map_text=(BUILD/'BoardTesting.map').read_text(encoding='utf-8-sig')
for name,address in symbols.items():
    matches=re.findall(r'^\s*'+re.escape(name)+r'\s+(0x[0-9a-fA-F]+)\s+Data\b',map_text,re.M)
    assert len(matches)==1 and int(matches[0],16)==address,name
image=BUILD/'BoardTesting.hex'
assert hashlib.sha256(image.read_bytes()).hexdigest()=='dc036d11adcd4553699f804c481d67b567c5918bf11fbc7c894e0c98805f0ede'
assert OPENOCD.is_file() and TCL.is_file()
base=[str(OPENOCD),'-s',str(SCRIPTS),'-f','interface/cmsis-dap.cfg','-c','adapter serial 98288F06029D','-c','transport select swd','-f','target/stm32f4x.cfg','-c','adapter speed 2000','-c','reset_config none','-c','gdb_port disabled','-c','tcl_port disabled','-c','telnet_port disabled']
plan={'action':'at_most_three_halt_read_resume_ADC_snapshots','source_configuration':source_plan['point_id'],'source_reference_path':str(source_plan_path),'frames':args.frames,'float32_samples_per_frame':4096,'bytes_per_frame':16384,'expected_measurement_mode':1,'expected_nominal_sample_rate_hz':2000000,'expected_buffer_addresses':['0x10000000','0x10004000'],'estimated_pause_seconds_per_frame':1,'read_addresses':{k:hex(v) for k,v in symbols.items()},'debugger_serial':'98288F06029D','requested_adapter_speed_khz':2000,'firmware_provenance':'Last verified build and map only; no current-flash readback claimed. Runtime pointer/mode/ready guards run while halted.','firmware_source_changes':False,'flash_programming':False,'reset_command':False,'approval_required':True,'approval_origin':'User-provided AGENTS.md requires confirmation before operations that may affect running hardware.','base_command':base,'capture_tcl':str(TCL),'output_root':str(WORK)}
if not args.execute:
    print(json.dumps(plan,ensure_ascii=False,indent=2))
    raise SystemExit(0)
if not args.user_approved_pause:
    raise SystemExit('Explicit approval for this halt/read/resume operation is required.')
point=plan['source_configuration']
assert source_plan['status'] in ('measured','measured_diagnostic','source_confirmed_diagnostic_ready') and source_plan['source_settings_confirmed']
if source_plan.get('requires_user_wiring_approval'):
    assert source_plan.get('wiring_approved_by_user') and source_plan.get('user_confirmed_wiring_ready')
stamp=datetime.now(timezone(timedelta(hours=8))).strftime('%Y%m%d_%H%M%S_%f')
out=WORK/('adc_snapshot_'+stamp);assert out.resolve().is_relative_to(ROOT.resolve());out.mkdir()
temp=out/'temporary';temp.mkdir()
env=dict(os.environ);env.update(TEMP=str(temp),TMP=str(temp),TMPDIR=str(temp))
command=base+['-c','set SNAPSHOT_DIR {'+out.as_posix()+'}','-c','set SNAPSHOT_COUNT '+str(args.frames),'-c','init; set c75rc [catch {source {'+TCL.as_posix()+'}} c75message]; if {$c75rc} {echo $c75message; shutdown error} else {shutdown}']
receipt={'plan':plan,'user_approved_pause':True,'command':command,'source_reference':source_plan,'output_directory':str(out),'dataset_role':'raw_adc_diagnostic_only','eligible_for_main_calibration_fit':False,'formal_coverage_increment':0}
try:
    proc=subprocess.run(command,cwd=ROOT,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=45)
    log=proc.stdout+'\n'+proc.stderr;receipt['exit_code']=proc.returncode
except subprocess.TimeoutExpired as err:
    receipt['exit_code']='timeout'
    log=(err.stdout or b'').decode('utf-8',errors='replace') if isinstance(err.stdout,bytes) else (err.stdout or '')
if receipt['exit_code']!=0:
    # Restoration only: no additional halt, reset or programming command.
    recovery=base+['-c','init; catch {resume} c75resume; echo C075_RECOVERY_STATE:[stm32f4x.cpu curstate]; shutdown']
    receipt['recovery_command']=recovery
    try:
        restored=subprocess.run(recovery,cwd=ROOT,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=15)
        receipt['recovery_exit_code']=restored.returncode
        log+='\nRECOVERY\n'+restored.stdout+'\n'+restored.stderr
    except subprocess.TimeoutExpired:
        receipt['recovery_exit_code']='timeout'
        log+='\nRECOVERY timeout: MCU running state could not be confirmed.\n'
(out/'openocd.log').write_text(log,encoding='utf-8')
frames=[]
for i in range(args.frames):
    binary=out/f'frame_{i}.bin';meta_path=out/f'frame_{i}.json'
    if not binary.is_file() or not meta_path.is_file():continue
    data=binary.read_bytes();assert len(data)==16384
    values=struct.unpack('<4096f',data)
    assert all(math.isfinite(x) and -1<=x<=3301 for x in values)
    info=json.loads(meta_path.read_text(encoding='utf-8-sig'))
    assert info['sample_count']==4096 and info['ready']==1 and info['buffer_state']==2 and info['measurement_mode']==1
    info.update({'binary_path':str(binary),'sha256':hashlib.sha256(data).hexdigest(),'minimum_mv':min(values),'maximum_mv':max(values),'mean_mv':math.fsum(values)/4096})
    frames.append(info)
receipt['frames']=frames;receipt['completed_frames']=len(frames)
receipt['pause_logs']=re.findall(r'C075_SNAPSHOT_RESUMED[^\r\n]*',log)
with (out/'receipt.json').open('x',encoding='utf-8') as f:json.dump(receipt,f,ensure_ascii=False,indent=2);f.write('\n')
print(json.dumps({'receipt':str(out/'receipt.json'),'completed_frames':len(frames),'exit_code':receipt['exit_code'],'pause_logs':receipt['pause_logs']},ensure_ascii=False,indent=2))
if receipt['exit_code']!=0 or len(frames)!=args.frames:raise SystemExit(1)

