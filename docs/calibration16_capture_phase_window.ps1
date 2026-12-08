param(
    [ValidatePattern('^[A-Za-z0-9_-]{1,80}$')][string]$PointId='D114_PHASE_WINDOW_CANDIDATE_C082',
    [ValidateRange(1,2147483647)][int]$WindowCount=32,
    [ValidateRange(1,3600)][int]$TimeoutSeconds=100,
    [ValidateRange(0,100)][int]$CalGuardCount=0,
    [ValidatePattern('^COM[0-9]+$')][string]$Port='COM14',
    [Parameter(Mandatory=$true)][string]$ReferencePlanPath,
    [Parameter(Mandatory=$true)][string]$RuntimeReceiptPath,
    [switch]$SourceConfirmed
)
$ErrorActionPreference='Stop'
if(-not $SourceConfirmed){throw 'Confirm current source settings before capture.'}
$reference=Get-Content -LiteralPath $ReferencePlanPath -Raw | ConvertFrom-Json
$runtime=Get-Content -LiteralPath $RuntimeReceiptPath -Raw | ConvertFrom-Json
if($runtime.phase_window_candidate_verified -ne $true -or
   $runtime.hex_sha256 -ne $reference.firmware_hex_sha256){throw 'Verified candidate receipt must match reference HEX SHA256.'}
if($reference.independent_validation -and -not $runtime.coefficients_frozen_for_validation){throw 'Reserved validation requires frozen coefficients.'}
$directory=Join-Path $PSScriptRoot 'calibration16_records'
$stamp=[TimeZoneInfo]::ConvertTimeBySystemTimeZoneId([DateTime]::UtcNow,'China Standard Time').ToString('yyyyMMdd_HHmmss_fff')
$prefix=Join-Path $directory ($PointId+'_'+$stamp)
$columns=@('record_type','schema_version','window_id','valid','flags','sample_rate_hz','start_sequence',
    'end_sequence','verify_sequence','blocks','sample_count','start_tick_ms','end_tick_ms','elapsed_ms',
    'skipped_blocks','overrun_delta','adc_error','max_processing_cycles','raw_fundamental_hz','voltage_scale',
    'max_residual_rms_mv','count')
for($row=0;$row -lt 5;$row++){
    foreach($name in @('order','raw_phase_deg','phase_deg','coherence','min_peak_mv','max_peak_mv')){
        $columns+=('row{0}_{1}' -f $row,$name)
    }
}
$template=Join-Path $directory 'D114_PRE_FLASH_C082_SOURCE_GUARD_20261206_192415_938.csv'
$calHeader=Get-Content -LiteralPath $template -TotalCount 1
if($calHeader.Split(',').Count -ne 76){throw 'CAL template must contain76 columns.'}
function New-CaptureWriter([string]$path){
    $stream=[System.IO.File]::Open($path,[System.IO.FileMode]::CreateNew,[System.IO.FileAccess]::Write,[System.IO.FileShare]::Read)
    $writer=[System.IO.StreamWriter]::new($stream,[System.Text.UTF8Encoding]::new($false));$writer.AutoFlush=$true
    return $writer
}
$rawWriter=$null;$phaseWriter=$null;$calWriter=$null
$serial=[System.IO.Ports.SerialPort]::new($Port,921600,[System.IO.Ports.Parity]::None,8,[System.IO.Ports.StopBits]::One)
$serial.Handshake=[System.IO.Ports.Handshake]::None;$serial.DtrEnable=$false;$serial.RtsEnable=$false
$serial.ReadTimeout=1000;$serial.NewLine=[string][char]10;$serial.Encoding=[System.Text.Encoding]::ASCII
$phaseCount=0;$validCount=0;$calCount=0;$otherCount=0;$errorText=$null;$arrival=@()
$timer=[System.Diagnostics.Stopwatch]::StartNew()
try{
    $rawWriter=New-CaptureWriter ($prefix+'.jsonl');$phaseWriter=New-CaptureWriter ($prefix+'.csv');$calWriter=New-CaptureWriter ($prefix+'_CAL.csv')
    $phaseWriter.WriteLine(($columns -join ','));$calWriter.WriteLine($calHeader)
    $serial.Open();$serial.DiscardInBuffer()
    while($timer.Elapsed.TotalSeconds -lt $TimeoutSeconds){
        if(($CalGuardCount -gt 0 -and $calCount -ge $CalGuardCount) -or
           ($CalGuardCount -eq 0 -and $phaseCount -ge $WindowCount)){break}
        try{$line=$serial.ReadLine().TrimEnd([char]13)}catch [System.TimeoutException]{continue}
        $when=$timer.Elapsed.TotalSeconds
        $rawWriter.WriteLine((@{elapsed_s=$when;line=$line}|ConvertTo-Json -Compress))
        $fields=$line.Split(',')
        if($fields[0] -eq 'PCAL'){
            if($fields.Count -ne 52 -or $fields[1] -ne '1'){throw 'Malformed PCAL retained in raw jsonl; stopping.'}
            $phaseWriter.WriteLine($line);$phaseCount++;$arrival+= $when
            if($fields[3] -eq '1'){$validCount++}
        }elseif($fields.Count -eq 76 -and $fields[0] -eq 'CAL' -and $fields[1] -eq '2'){
            $calWriter.WriteLine($line);$calCount++
        }else{$otherCount++}
    }
    if(($CalGuardCount -gt 0 -and $calCount -lt $CalGuardCount) -or
       ($CalGuardCount -eq 0 -and $phaseCount -lt $WindowCount)){$errorText='Timeout; all available outcomes retained.'}
}catch{$errorText=$_.Exception.Message}
finally{
    if($serial.IsOpen){$serial.Close()};$serial.Dispose();$timer.Stop()
    foreach($writer in @($rawWriter,$phaseWriter,$calWriter)){if($null -ne $writer){$writer.Dispose()}}
}
$metadata=[ordered]@{
    point_id=$PointId;reference_plan=$ReferencePlanPath;runtime_receipt=$RuntimeReceiptPath
    csv_path=($prefix+'.csv');cal_csv_path=($prefix+'_CAL.csv');raw_jsonl=($prefix+'.jsonl')
    requested_outcomes=$WindowCount;guard_CAL_requested=$CalGuardCount;received_outcomes=$phaseCount
    valid_windows=$validCount;invalid_windows=($phaseCount-$validCount);cal_records=$calCount;other_lines=$otherCount
    arrival_seconds=$arrival;error=$errorText;elapsed_seconds=$timer.Elapsed.TotalSeconds
    port=$Port;baud=921600;serial_read_only=$true;dtr=$false;rts=$false
    reference=$reference;runtime=$runtime;all_outcomes_retained=$true;formal_coverage_increment=0
    eligible_for_main_calibration_fit=$false;independent_validation=$false
}
if(Test-Path -LiteralPath ($prefix+'.csv')){$metadata.csv_sha256=(Get-FileHash -LiteralPath ($prefix+'.csv') -Algorithm SHA256).Hash.ToLowerInvariant()}
$metaWriter=New-CaptureWriter ($prefix+'.json');$metaWriter.Write(($metadata|ConvertTo-Json -Depth 30));$metaWriter.Dispose()
[ordered]@{metadata=($prefix+'.json');received=$phaseCount;valid=$validCount;cal_records=$calCount;error=$errorText}|ConvertTo-Json
if($null -ne $errorText){exit 1}
