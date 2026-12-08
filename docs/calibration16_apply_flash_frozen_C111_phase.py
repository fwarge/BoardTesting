"""已批准候选的备份、基线比较、编程校验、读回与启动核实；默认只给计划。"""
from pathlib import Path
from datetime import datetime, timezone, timedelta
import argparse
import csv
import hashlib
import json
import os
import struct
import subprocess
import time

ROOT=Path(__file__).resolve().parents[1]
RECORDS=ROOT/'docs/calibration16_records'
WORK=RECORDS/'phase_window_frozen_C111_phase_candidate_20261206'
PLAN=json.loads((WORK/'flash_and_runtime_plan.json').read_text(encoding='utf-8'))
BUILD=Path(PLAN['build_directory'])
OPENOCD=Path(r'C:\Users\23077\.eide\tools\openocd_7a1adfbec_mingw32\bin\openocd.exe')
SCRIPTS=OPENOCD.parent.parent/'share/openocd/scripts'
BASE=[str(OPENOCD),'-s',str(SCRIPTS),'-f','interface/cmsis-dap.cfg','-c','adapter serial 98288F06029D',
      '-c','transport select swd','-f','target/stm32f4x.cfg','-c','adapter speed 2000',
      '-c','reset_config none','-c','gdb_port disabled','-c','tcl_port disabled','-c','telnet_port disabled']

def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()

def hex_bytes(path):
    result={};upper=0;eof=False
    for line in path.read_text().splitlines():
        assert line.startswith(':');data=bytes.fromhex(line[1:])
        assert len(data)==data[0]+5 and sum(data)%256==0
        size,address,kind=data[0],int.from_bytes(data[1:3],'big'),data[3]
        if kind==4:upper=int.from_bytes(data[4:6],'big')<<16
        elif kind==0:
            for i in range(size):
                absolute=upper+address+i
                assert 0x08000000<=absolute<0x08080000 and absolute not in result
                result[absolute]=data[4+i]
        elif kind==1:eof=True
    assert eof and result
    return result

def compare_dump(path,expected):
    data=path.read_bytes();assert len(data)==0x80000
    differences=sum(data[address-0x08000000]!=value for address,value in expected.items())
    assert differences==0,('Flash内容不符',differences)
    return {'bytes':len(data),'sha256':sha(path),'compared_hex_bytes':len(expected),'mismatched_bytes':differences}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--execute',action='store_true')
    parser.add_argument('--user-approved',action='store_true')
    parser.add_argument('--pre-guard',type=Path,required=True)
    args=parser.parse_args()
    assert sha(BUILD/'BoardTesting.hex')==PLAN['hex_sha256']
    baseline=Path(PLAN['onboard_baseline_hex']);assert sha(baseline)==PLAN['onboard_baseline_hex_sha256']
    manifest=json.loads((BUILD/'build_manifest.json').read_text(encoding='utf-8'))
    for filename,digest in manifest['input_hashes'].items():
        if Path(filename).as_posix() == 'FFT/FFT.h':
            assert sha(ROOT/filename) in (sha(WORK/'baseline/FFT.h'),sha(WORK/'FFT.h'))
        else:
            assert sha(ROOT/filename)==digest,filename
    assert sha(ROOT/'FFT/FFT.c')==sha(WORK/'FFT.c')
    proposal=json.loads((WORK/'proposal.json').read_text(encoding='utf-8'))
    assert sha(Path(proposal['frozen_fit']))==proposal['frozen_fit_sha256']
    reference=json.loads((RECORDS/'D116_FROZEN_C111_PHASE_C082_reference_plan.json').read_text(encoding='utf-8'))
    with args.pre_guard.open(encoding='utf-8-sig',newline='') as f:rows=list(csv.DictReader(f))
    assert len(rows)>=1
    for row in rows:
        assert row['record_type']=='CAL' and row['schema_version']=='2' and row['mode']=='1'
        assert float(row['input_load_factor'])==float(row['voltage_scale'])==1.
        assert row['valid']=='1' and int(row['component_count'])==5 and int(row['adc_error_code'])==int(row['saturated_count'])==0
        for i,c in enumerate(reference['components']):
            assert int(row[f'row{i}_harmonic_order'])==c['order']
            assert abs(float(row[f'row{i}_frequency_calibrated_hz'])-c['frequency_hz'])<100
            assert .75*c['amplitude_peak_mv']<float(row[f'row{i}_amplitude_raw_peak_mv'])<1.25*c['amplitude_peak_mv']
    assert OPENOCD.is_file() and reference['firmware_hex_sha256']==PLAN['hex_sha256']
    if not args.execute:
        print(json.dumps({'plan':PLAN,'pre_guard_passed':True,'no_device_access':True},ensure_ascii=False));return
    if not args.user_approved:parser.error('必须先获得本次烧录与复位同意')
    stamp=datetime.now(timezone(timedelta(hours=8))).strftime('%Y%m%d_%H%M%S_%f')
    out=BUILD/('deployment_'+stamp);out.mkdir();(out/'temporary').mkdir()
    env=dict(os.environ,TEMP=str(out/'temporary'),TMP=str(out/'temporary'),TMPDIR=str(out/'temporary'))
    receipt={'user_approved':True,'user_approval_text':'同意','scope':'本次同意后只应用冻结C111四项常规相位系数、备份D115镜像、编程校验复位；C082配置D116连续32窗口诊断',
             'hex_sha256':PLAN['hex_sha256'],'build_manifest':str(BUILD/'build_manifest.json'),
             'onboard_baseline_hex_sha256':PLAN['onboard_baseline_hex_sha256'],
             'pre_guard_csv':str(args.pre_guard),'pre_guard_sha256':sha(args.pre_guard),
             'pre_guard_passed':True,'commands':[],'flash_written':False,'phase_window_candidate_verified':False,
             'verification_scope':'image_readback_and_startup_variables_only; target timing/phase still pending',
             'formal_coverage_increment':0,'deployment_directory':str(out)}
    def save():
        (out/'runtime_validation.json').write_text(json.dumps(receipt,ensure_ascii=False,indent=2),encoding='utf-8')
    def run(stage,tcl,timeout=45):
        command=BASE+['-c',tcl];receipt['commands'].append({'stage':stage,'command':command});save()
        p=subprocess.run(command,cwd=ROOT,env=env,capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=timeout)
        log=p.stdout+'\n'+p.stderr;(out/(stage+'.log')).write_text(log,encoding='utf-8')
        receipt['commands'][-1].update(exit_code=p.returncode,log=str(out/(stage+'.log')));save()
        if p.returncode:raise RuntimeError(stage+': '+log[-1800:])
        return log
    try:
        backup=out/'before_flash.bin'
        tcl='init; set rc [catch {halt 1000; dump_image {'+backup.as_posix()+'} 0x08000000 0x80000} msg]; set rr [catch {resume} rmsg]; echo PHASE_MCU_STATE:[stm32f4x.cpu curstate]; if {$rc || $rr} {echo $msg; echo $rmsg; shutdown error} else {shutdown}'
        log=run('backup',tcl);assert 'PHASE_MCU_STATE:running' in log
        receipt['pre_flash_backup']=compare_dump(backup,hex_bytes(baseline));save()
        header=ROOT/'FFT/FFT.h'
        previous_header=header.read_bytes()
        (out/'production_FFT.h_before').write_bytes(previous_header)
        header.write_bytes((WORK/'FFT.h').read_bytes())
        assert sha(header)==sha(WORK/'FFT.h')
        receipt['production_header_application']={'file':str(header),'before_sha256':hashlib.sha256(previous_header).hexdigest(),'after_sha256':sha(header),'scope':'four conventional phase constants only','compiled_header':str(WORK/'FFT.h'),'staged_header_matches_production':True}
        save()
        print('旧Flash已备份，全部基线HEX字节一致；开始已批准的编程。',flush=True)
        receipt['program_started']=True;save()
        log=run('program','program {'+(BUILD/'BoardTesting.hex').as_posix()+'} verify reset exit',45)
        assert 'Programming Finished' in log and 'Verified OK' in log
        receipt.update(flash_written=True,flash_program_verified=True,flash_reset_requested=True);save()
        time.sleep(.5)
        readback=out/'candidate_readback.bin';ram=out/'startup_ram.bin'
        tcl='init; set rc [catch {halt 1000; dump_image {'+readback.as_posix()+'} 0x08000000 0x80000; dump_image {'+ram.as_posix()+'} 0x20000000 0x80} msg]; set rr [catch {resume} rmsg]; echo PHASE_MCU_STATE:[stm32f4x.cpu curstate]; if {$rc || $rr} {echo $msg; echo $rmsg; shutdown error} else {shutdown}'
        log=run('readback',tcl);assert 'PHASE_MCU_STATE:running' in log
        receipt['candidate_readback']=compare_dump(readback,hex_bytes(BUILD/'BoardTesting.hex'))
        symbols=json.loads((WORK/'candidate_debug_symbols.json').read_text(encoding='utf-8'))['critical'];data=ram.read_bytes();assert len(data)==0x80
        values={}
        for name,fmt in [('CurrentMeasurementMode','B'),('ADCs_SampleRate_Hz','I'),('ADCs_ErrorCode','I'),('FFT_50OhmCalibrationFactor','f')]:
            symbol=symbols[name];offset=symbol['address']-0x20000000;assert 0<=offset<=len(data)-struct.calcsize(fmt)
            values[name]=struct.unpack_from('<'+fmt,data,offset)[0]
        assert values=={'CurrentMeasurementMode':1,'ADCs_SampleRate_Hz':2000000,'ADCs_ErrorCode':0,'FFT_50OhmCalibrationFactor':1.0},values
        receipt.update(startup_variables=values,new_map_used=True,phase_window_candidate_verified=True,mcu_running_confirmed=True)
        save();print(json.dumps({'runtime_receipt':str(out/'runtime_validation.json'),'program_verified':True,'readback_verified':True,'mcu_running':True,'startup':values},ensure_ascii=False),flush=True)
    except Exception as exc:
        receipt['error']=repr(exc);save()
        try:run('recovery','init; catch {resume} msg; echo PHASE_MCU_STATE:[stm32f4x.cpu curstate]; shutdown',15)
        except Exception as recovery:receipt['recovery_error']=repr(recovery)
        save();raise
    (WORK/'latest_deployment.txt').write_text(str(out),encoding='utf-8')

if __name__=='__main__':main()
