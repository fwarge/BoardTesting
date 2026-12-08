"""PCAL v1离线解析与只接收串口采集。运行采集前须另行批准并验证候选固件。"""
from pathlib import Path
from datetime import datetime, timezone, timedelta
import argparse
import csv
import hashlib
import json
import math
import time

ROOT = Path(__file__).resolve().parents[1]
COLUMNS = ['record_type', 'schema_version', 'window_id', 'valid', 'flags',
           'sample_rate_hz', 'start_sequence', 'end_sequence', 'verify_sequence',
           'blocks', 'sample_count', 'start_tick_ms', 'end_tick_ms', 'elapsed_ms',
           'skipped_blocks', 'overrun_delta', 'adc_error', 'max_processing_cycles',
           'raw_fundamental_hz', 'voltage_scale', 'max_residual_rms_mv', 'count']
for row in range(5):
    COLUMNS.extend(f'row{row}_{name}' for name in
                   ['order', 'raw_phase_deg', 'phase_deg', 'coherence', 'min_peak_mv', 'max_peak_mv'])
FLOAT_COLUMNS = {18, 19, 20} | {22+6*r+c for r in range(5) for c in range(1, 6)}


def parse(line):
    fields = next(csv.reader([line.strip()]))
    if len(fields) != 52 or fields[:2] != ['PCAL', '1']:
        raise ValueError('PCAL v1必须固定52列')
    result = dict(zip(COLUMNS[:2], fields[:2]))
    for i in range(2, 52):
        value = float(fields[i]) if i in FLOAT_COLUMNS else int(fields[i])
        if not math.isfinite(value):
            raise ValueError('禁止NaN/Inf')
        if i not in FLOAT_COLUMNS and not 0 <= value <= 0xffffffff:
            raise ValueError('整数超出uint32范围')
        result[COLUMNS[i]] = value
    if result['valid'] not in (0, 1) or not 0 <= result['count'] <= 5:
        raise ValueError('valid/count非法')
    if result['sample_count'] != result['blocks']*4096:
        raise ValueError('样本数与块数不符')
    if (result['end_tick_ms']-result['start_tick_ms']) & 0xffffffff != result['elapsed_ms']:
        raise ValueError('窗口时钟差不符')
    orders = [result[f'row{r}_order'] for r in range(result['count'])]
    if orders != sorted(set(orders)) or any(not 1 <= h <= 16 for h in orders):
        raise ValueError('阶次非法或未升序去重')
    if result['valid']:
        if (result['flags'] or result['adc_error'] or not 256 <= result['blocks'] <= 512
                or not 1000 <= result['elapsed_ms'] <= 1900 or not orders or orders[0] != 1):
            raise ValueError('有效标志与质量条件矛盾')
        delta = (result['end_sequence']-result['start_sequence']) & 0xffffffff
        verify_delta = (result['verify_sequence']-result['end_sequence']) & 0xffffffff
        if not result['blocks']-1 <= delta < 0x80000000 or not 0 < verify_delta < 0x80000000:
            raise ValueError('有效窗口序号范围错误')
        for r in range(result['count']):
            if (not .98-1e-6 <= result[f'row{r}_coherence'] <= 1.00001
                    or not 0 <= result[f'row{r}_raw_phase_deg'] < 360
                    or not 0 <= result[f'row{r}_phase_deg'] < 360
                    or not 2.5 <= result[f'row{r}_min_peak_mv'] <= result[f'row{r}_max_peak_mv']):
                raise ValueError('有效窗口分量质量条件矛盾')
    return result


def summarize(records, reference):
    errors, last = {}, None
    for record in records:
        if last is not None:
            delta = (record['window_id']-last['window_id']) & 0xffffffff
            if delta != 1:
                raise ValueError('PCAL窗口ID不连续，可能丢失失败窗口')
            if record['valid'] and last['valid']:
                delta = (record['start_sequence']-last['verify_sequence']) & 0xffffffff
                if not 0 < delta < 0x80000000:
                    raise ValueError('窗口重叠或倒序')
        last = record
        if not record['valid']:
            continue
        expected = {c['order']: c for c in reference['components']}
        orders = [record[f'row{r}_order'] for r in range(record['count'])]
        if orders != sorted(expected) or abs(record['voltage_scale']-reference['voltage_scale']) > 1e-6:
            raise ValueError('分量/倍率与已确认参考不符')
        if len(orders)<2 or record['sample_rate_hz']!=2000000:
            raise ValueError('本次正式输入须为2～5分量且名义采样率2MHz')
        for r, h in enumerate(orders):
            frequency=record['raw_fundamental_hz']*1.000075246*h
            if abs(frequency-expected[h]['frequency_hz'])>100.:
                raise ValueError('频率偏离已确认参考，停止采集')
            peak=expected[h]['amplitude_peak_mv']
            if not .75*peak<=record[f'row{r}_min_peak_mv']<=record[f'row{r}_max_peak_mv']<=1.25*peak:
                raise ValueError('幅度偏离已确认参考，停止采集')
            if h == 1:
                continue
            e = (record[f'row{r}_phase_deg']-expected[h]['relative_phase_deg']+180.) % 360.-180.
            errors.setdefault(h, []).append(e)
    return {
        'total_window_outcomes': len(records), 'valid_windows': sum(r['valid'] for r in records),
        'invalid_windows': sum(not r['valid'] for r in records),
        'all_outcomes_retained': True,
        'max_absolute_phase_error_deg': {h:max(map(abs, values)) for h,values in errors.items()},
        'phase_pass_32_windows': len(records)==32 and all(r['valid'] for r in records)
            and bool(errors) and all(max(map(abs, values))<=1. for values in errors.values()),
        'formal_coverage_increment': 0, 'eligible_for_main_calibration_fit': False,
        'note': '仅判断本批相位；不代替原始CAL幅度/频率验收，不重新标记历史批次。',
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--reference', type=Path, required=True)
    parser.add_argument('--replay', type=Path)
    parser.add_argument('--port', default='COM14')
    parser.add_argument('--windows', type=int, default=32)
    parser.add_argument('--timeout', type=float, default=100.)
    parser.add_argument('--point-id', default='D114_PHASE_WINDOW_CANDIDATE')
    parser.add_argument('--runtime-receipt', type=Path)
    parser.add_argument('--source-confirmed', action='store_true')
    args = parser.parse_args()
    reference = json.loads(args.reference.read_text(encoding='utf-8-sig'))
    if args.replay:
        records = [parse(line) for line in args.replay.read_text().splitlines() if line.startswith('PCAL,')]
        print(json.dumps(summarize(records,reference),ensure_ascii=False));return
    if not args.runtime_receipt or not args.source_confirmed:
        parser.error('采集需要已验证烧录回执及当前信号源设置确认；本工具不会烧录或复位')
    if args.windows < 1 or args.timeout <= 0 or not args.point_id.replace('_','').replace('-','').isalnum():
        parser.error('采集参数非法')
    receipt = json.loads(args.runtime_receipt.read_text(encoding='utf-8-sig'))
    if receipt.get('phase_window_candidate_verified') is not True or not receipt.get('hex_sha256'):
        parser.error('回执必须明确phase_window_candidate_verified与已读回校验的hex_sha256')
    if reference.get('firmware_hex_sha256') != receipt['hex_sha256']:
        parser.error('参考计划与已验证候选固件SHA256不一致')
    if reference.get('independent_validation') and not receipt.get('coefficients_frozen_for_validation'):
        parser.error('保留V点须先冻结模型；诊断候选阶段不得消耗独立验收配置')
    import serial
    out = ROOT/'docs/calibration16_records'
    stamp = datetime.now(timezone(timedelta(hours=8))).strftime('%Y%m%d_%H%M%S_%f')
    prefix = out/(args.point_id+'_'+stamp)
    records, arrival, error = [], [], None
    port = serial.Serial(port=None, baudrate=921600, timeout=1)
    port.dtr=False;port.rts=False;port.port=args.port
    start=time.monotonic()
    with prefix.with_suffix('.jsonl').open('x',encoding='utf-8') as raw, prefix.with_suffix('.csv').open('x',encoding='utf-8',newline='') as csvfile:
        writer=csv.writer(csvfile);writer.writerow(COLUMNS)
        try:
            port.open();port.reset_input_buffer()
            while len(records)<args.windows and time.monotonic()-start<args.timeout:
                line=port.readline().decode('ascii',errors='replace').strip()
                if not line:continue
                when=time.monotonic()-start
                raw.write(json.dumps({'elapsed_s':when,'line':line},ensure_ascii=False)+'\n');raw.flush()
                if not line.startswith('PCAL,'):continue
                record=parse(line);records.append(record);arrival.append(when)
                writer.writerow([record[c] for c in COLUMNS]);csvfile.flush()
                summarize(records,reference)
            if len(records)<args.windows:error='超时：未收齐请求的完整窗口结果，保留全部行'
        except Exception as exc:
            error=str(exc)
        finally:
            if port.is_open:port.close()
        try:summary=summarize(records,reference)
        except ValueError as exc:summary={'phase_pass_32_windows':False};error=str(exc)
    summary.update({'requested_outcomes':args.windows,'received_outcomes':len(records),'error':error,
                    'arrival_seconds':arrival,'reference':reference,'runtime_receipt':receipt,
                    'raw_jsonl':str(prefix.with_suffix('.jsonl')),'csv_sha256':hashlib.sha256(prefix.with_suffix('.csv').read_bytes()).hexdigest(),
                    'serial_read_only':True,'dtr':False,'rts':False,'flash_written':False})
    intervals=[b-a for a,b in zip(arrival,arrival[1:])]
    summary['max_host_interval_s']=max(intervals,default=None)
    summary['response_pass']=len(intervals)>0 and max(intervals)<=2.0
    summary['overall_window_pass']=bool(summary.get('phase_pass_32_windows') and summary['response_pass'] and not error)
    prefix.with_suffix('.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'path':str(prefix),'received':len(records),'error':error},ensure_ascii=False))
    if error:raise SystemExit(1)


if __name__ == '__main__':
    main()
