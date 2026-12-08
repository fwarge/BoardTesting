"""分析完整PCAL批次及其原CAL，保留失败、检查连续性与配对；不控制硬件。"""
from pathlib import Path
import argparse
import csv
import hashlib
import json
import math
import statistics
from calibration16_phase_window_records import parse, summarize


def circular_mean(values):
    return math.degrees(math.atan2(sum(math.sin(math.radians(v)) for v in values),
                                  sum(math.cos(math.radians(v)) for v in values))) % 360.


def analyze(metadata_path):
    meta=json.loads(metadata_path.read_text(encoding='utf-8-sig'))
    reference=meta['reference']
    csv_path=Path(meta['csv_path'])
    with csv_path.open(encoding='utf-8-sig',newline='') as f:
        reader=csv.reader(f);next(reader);records=[parse(','.join(row)) for row in reader]
    result=summarize(records,reference)
    digest=hashlib.sha256(csv_path.read_bytes()).hexdigest()
    assert digest==meta['csv_sha256']
    valid=[r for r in records if r['valid']]
    intervals=[b-a for a,b in zip(meta['arrival_seconds'],meta['arrival_seconds'][1:])]
    result.update(metadata=str(metadata_path.resolve()),csv_sha256=digest,
                  elapsed_ms_range=[min(r['elapsed_ms'] for r in records),max(r['elapsed_ms'] for r in records)],
                  blocks_range=[min(r['blocks'] for r in records),max(r['blocks'] for r in records)],
                  host_interval_s_range=[min(intervals),max(intervals)] if intervals else [],
                  max_processing_cycles=max(r['max_processing_cycles'] for r in records),
                  max_processing_ms=max(r['max_processing_cycles'] for r in records)/168000.,
                  window_id_range=[records[0]['window_id'],records[-1]['window_id']],
                  response_pass=len(records)==32 and len(valid)==32 and bool(intervals)
                    and all(1000<=r['elapsed_ms']<=1900 for r in records) and max(intervals)<=2.,
                  phase_stats={},source_capture_error=meta['error'],
                  eligible_for_main_calibration_fit=False,formal_coverage_increment=0,
                  independent_validation=False)
    for i,component in enumerate(reference['components']):
        if not valid:continue
        h=component['order'];values=[r[f'row{i}_phase_deg'] for r in valid]
        raw=[r[f'row{i}_raw_phase_deg'] for r in valid]
        errors=[(v-component['relative_phase_deg']+180.)%360.-180. for v in values]
        angles=sorted(v%360 for v in values)
        gaps=[b-a for a,b in zip(angles,angles[1:])]+[angles[0]+360.-angles[-1]]
        arc=360.-max(gaps);mean=circular_mean(values)
        result['phase_stats'][h]={
            'reference_deg':component['relative_phase_deg'],'circular_mean_deg':mean,
            'raw_circular_mean_deg':circular_mean(raw),
            'mean_signed_error_deg':(mean-component['relative_phase_deg']+180.)%360.-180.,
            'max_absolute_error_deg':max(map(abs,errors)),
            'std_unwrapped_error_deg':statistics.stdev(errors) if len(errors)>1 else 0.,
            'covering_arc_deg':arc,'oracle_constant_minimax_floor_deg':arc/2.,
            'oracle_floor_is_not_applied_correction':True,
            'all32_pass':len(records)==32 and len(valid)==32 and max(map(abs,errors))<=1.}
    calrows=list(csv.DictReader(Path(meta['cal_csv_path']).open(encoding='utf-8-sig',newline='')))
    good_cal=[]
    for row in calrows:
        if (row['mode']=='1' and row['valid']=='1'
            and int(row['component_count'])==len(reference['components'])
            and float(row['input_load_factor'])==float(row['voltage_scale'])==1.
            and int(row['saturated_count'])==int(row['adc_error_code'])==0
            and all(int(row[f'row{i}_harmonic_order'])==c['order'] for i,c in enumerate(reference['components']))):
            good_cal.append(row)
    result['original_CAL_records']=len(calrows)
    result['original_CAL_invalid_records']=len(calrows)-len(good_cal)
    result['original_CAL_32_complete']=len(calrows)==len(good_cal)==32
    seqs=[int(row['block_sequence']) for row in calrows]
    result['original_CAL_all_paired']=len(set(seqs))==len(seqs) and all(r['verify_sequence'] in seqs for r in valid)
    metrics={}
    if good_cal:
        for i,c in enumerate(reference['components']):
            metrics[f"H{c['order']}_frequency_hz"]=max(abs(float(row[f'row{i}_frequency_calibrated_hz'])-c['frequency_hz']) for row in good_cal)
            metrics[f"H{c['order']}_peak_mv"]=max(abs(float(row[f'row{i}_amplitude_frame_peak_mv'])-c['amplitude_peak_mv']) for row in good_cal)
        metrics['total_vpp_mv']=max(abs(float(row['vpp_frame_mv'])-reference['ideal_total_vpp_mv']) for row in good_cal)
        metrics['ac_rms_mv']=max(abs(float(row['rms_frame_mv'])-reference['ideal_ac_rms_mv']) for row in good_cal)
    result['single_frame_metrics_max_error']=metrics
    result['amplitude_pass_1mv']=result['original_CAL_32_complete'] and all(v<=1. for k,v in metrics.items() if k.endswith('_mv'))
    result['frequency_printed_exact']=result['original_CAL_32_complete'] and all(v==0. for k,v in metrics.items() if k.endswith('_hz'))
    result['overall_this_configuration_pass']=bool(result['response_pass'] and result['phase_pass_32_windows']
        and result['amplitude_pass_1mv'] and result['frequency_printed_exact'] and result['original_CAL_all_paired']
        and not result['source_capture_error'])
    result['global_accuracy_pass_claim']=False
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--metadata',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();result=analyze(args.metadata)
    with args.output.open('x',encoding='utf-8') as f:json.dump(result,f,ensure_ascii=False,indent=2)
    print(json.dumps(result,ensure_ascii=False))
