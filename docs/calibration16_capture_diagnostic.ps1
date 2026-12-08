param(
    [ValidatePattern('^[A-Za-z0-9_-]{1,60}$')]
    [string]$PointId = 'D076_CONV_SOURCE_OFF_NOISE',
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port = 'COM14',
    [ValidateRange(1,128)]
    [int]$FrameCount = 32,
    [ValidateRange(1,180)]
    [int]$TimeoutSeconds = 60,
    [Parameter(Mandatory=$true)]
    [string]$ReferencePlanPath,
    [switch]$UserConfirmed
)
$ErrorActionPreference = 'Stop'
if (-not $UserConfirmed) { throw 'Confirm the source-off setup with the user before capture.' }
$reference = Get-Content -LiteralPath $ReferencePlanPath -Raw | ConvertFrom-Json
if ($reference.point_id -ne $PointId -or $reference.source_output_enabled -ne $false -or
    $reference.eligible_for_main_calibration_fit -ne $false) {
    throw 'This capture requires the source-off diagnostic reference.'
}
$recordDirectory = Join-Path $PSScriptRoot 'calibration16_records'
$columns = (Get-Content -LiteralPath $reference.record_schema_template_csv -TotalCount 1).Split(',')
if ($columns.Count -ne 76) { throw 'Expected schema2 with76 columns.' }
$recordTime = [TimeZoneInfo]::ConvertTimeBySystemTimeZoneId([DateTime]::UtcNow,'China Standard Time')
$name = '{0}_{1}' -f $PointId,$recordTime.ToString('yyyyMMdd_HHmmss_fff')
$csvPath = Join-Path $recordDirectory ($name+'.csv')
$jsonPath = Join-Path $recordDirectory ($name+'.json')
$serial = [System.IO.Ports.SerialPort]::new($Port,921600,[System.IO.Ports.Parity]::None,8,[System.IO.Ports.StopBits]::One)
$serial.Handshake = [System.IO.Ports.Handshake]::None
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.ReadTimeout = 1000
$serial.NewLine = [string][char]10
$serial.Encoding = [System.Text.Encoding]::ASCII
$writer = $null
$accepted = 0
$discarded = 0
$validToneRecords = 0
$adcErrorRecords = 0
$saturatedRecords = 0
$errorText = $null
$started = [DateTime]::UtcNow
$deadline = $started.AddSeconds($TimeoutSeconds)
try {
    $serial.Open()
    $serial.DiscardInBuffer()
    $stream = [System.IO.File]::Open($csvPath,[System.IO.FileMode]::CreateNew,[System.IO.FileAccess]::Write,[System.IO.FileShare]::Read)
    $writer = [System.IO.StreamWriter]::new($stream,[System.Text.UTF8Encoding]::new($false))
    $writer.AutoFlush = $true
    $writer.WriteLine(($columns -join ','))
    while ($accepted -lt $FrameCount -and [DateTime]::UtcNow -lt $deadline) {
        try { $line = $serial.ReadLine().TrimEnd([char]13) }
        catch [System.TimeoutException] { continue }
        $fields = $line.Split(',')
        if ($fields.Count -ne 76 -or $fields[0] -ne 'CAL' -or $fields[1] -ne '2') {
            $discarded++
            continue
        }
        $writer.WriteLine($line)
        $accepted++
        if ($fields[8] -eq '1') { $validToneRecords++ }
        if ($fields[73] -ne '0') { $saturatedRecords++ }
        if ($fields[75] -ne '0') { $adcErrorRecords++ }
    }
}
catch { $errorText=$_.Exception.Message }
finally {
    if ($null -ne $writer) { $writer.Dispose() }
    if ($serial.IsOpen) { $serial.Close() }
    $serial.Dispose()
}
$metadata = [ordered]@{
    point_id=$PointId
    port=$Port
    baud=921600
    format='8N1'
    started_utc=$started.ToString('o')
    completed_utc=[DateTime]::UtcNow.ToString('o')
    csv_path=$csvPath
    accepted_records=$accepted
    requested_records=$FrameCount
    valid_tone_records=$validToneRecords
    adc_error_records=$adcErrorRecords
    saturated_records=$saturatedRecords
    discarded_lines=$discarded
    error=$errorText
    source_output_enabled=$false
    source_settings_confirmed_by_user=$true
    reference_plan=$ReferencePlanPath
    reference=$reference
    dataset_role=$reference.dataset_role
    eligible_for_main_calibration_fit=$false
    formal_coverage_increment=0
    note='All schema2 CAL rows retained, including valid=0. No-signal phase fields are undefined; this is not a formal calibration/acceptance batch.'
}
if (Test-Path -LiteralPath $csvPath) {
    $metadata.csv_sha256=(Get-FileHash -LiteralPath $csvPath -Algorithm SHA256).Hash.ToLowerInvariant()
}
$metadataStream=[System.IO.File]::Open($jsonPath,[System.IO.FileMode]::CreateNew)
$metadataWriter=[System.IO.StreamWriter]::new($metadataStream,[System.Text.UTF8Encoding]::new($false))
try { $metadataWriter.WriteLine(($metadata | ConvertTo-Json -Depth 8)) }
finally { $metadataWriter.Dispose() }
$metadata | ConvertTo-Json -Depth 8
if ($null -ne $errorText) { throw $errorText }
if ($accepted -lt $FrameCount) { throw 'Diagnostic capture timed out before enough raw records.' }

