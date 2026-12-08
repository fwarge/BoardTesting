param(
    [Parameter(Mandatory = $true)]
    [ValidatePattern('^[A-Za-z0-9_-]{1,60}$')]
    [string]$PointId,
    [ValidatePattern('^COM[0-9]+$')]
    [string]$Port = 'COM14',
    [ValidateRange(1, 1000)]
    [int]$FrameCount = 32,
    [ValidateRange(1, 3600)]
    [int]$TimeoutSeconds = 180
)

$ErrorActionPreference = 'Stop'
$recordDirectory = Join-Path $PSScriptRoot 'calibration16_records'
$recordTime = [TimeZoneInfo]::ConvertTimeBySystemTimeZoneId([DateTime]::UtcNow, 'China Standard Time')
$recordName = '{0}_{1}' -f $PointId, $recordTime.ToString('yyyyMMdd_HHmmss_fff')
$csvPath = Join-Path $recordDirectory ($recordName + '.csv')
$metadataPath = Join-Path $recordDirectory ($recordName + '.json')
$columns = @(
    'record_type', 'schema_version', 'block_sequence', 'sample_rate_nominal_hz',
    'sample_rate_calibrated_hz', 'mode', 'input_load_factor', 'voltage_scale',
    'valid', 'component_count', 'fundamental_raw_hz', 'fundamental_unsnapped_hz',
    'fundamental_frame_hz', 'fundamental_display_hz', 'vpp_frame_mv',
    'rms_frame_mv', 'vpp_display_mv', 'rms_display_mv', 'dc_adc_fit_mv'
)
$componentColumns = @(
    'harmonic_order', 'frequency_raw_hz', 'frequency_calibrated_hz',
    'amplitude_raw_peak_mv', 'amplitude_frame_peak_mv', 'amplitude_display_peak_mv',
    'phase_raw_rad', 'relative_phase_raw_deg', 'phase_calibrated_rad',
    'relative_phase_calibrated_deg'
)
for ($row = 0; $row -lt 5; $row++) {
    foreach ($column in $componentColumns) {
        $columns += ('row{0}_{1}' -f $row, $column)
    }
}
$columns += @('adc_min_mv', 'adc_max_mv', 'adc_mean_mv', 'adc_ac_rms_mv',
    'saturated_count', 'dma_overrun_count', 'adc_error_code')

$serial = [System.IO.Ports.SerialPort]::new($Port, 921600,
    [System.IO.Ports.Parity]::None, 8, [System.IO.Ports.StopBits]::One)
$serial.Handshake = [System.IO.Ports.Handshake]::None
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.ReadTimeout = 1000
$serial.NewLine = "`n"
$serial.Encoding = [System.Text.Encoding]::ASCII
$writer = $null
$acceptedCount = 0
$usableCount = 0
$discardedCount = 0
$captureError = $null
$startedUtc = [DateTime]::UtcNow
$deadline = $startedUtc.AddSeconds($TimeoutSeconds)

try {
    $serial.Open()
    $serial.DiscardInBuffer()
    [System.IO.Directory]::CreateDirectory($recordDirectory) | Out-Null
    $stream = [System.IO.File]::Open($csvPath, [System.IO.FileMode]::CreateNew,
        [System.IO.FileAccess]::Write, [System.IO.FileShare]::Read)
    $writer = [System.IO.StreamWriter]::new($stream, [System.Text.UTF8Encoding]::new($false))
    $writer.AutoFlush = $true
    $writer.WriteLine(($columns -join ','))
    while ($usableCount -lt $FrameCount -and [DateTime]::UtcNow -lt $deadline) {
        try {
            $line = $serial.ReadLine().TrimEnd([char]13)
        }
        catch [System.TimeoutException] {
            continue
        }
        $fields = $line.Split(',')
        if ($fields.Count -ne 76 -or $fields[0] -notin @('CAL', 'ACAL') -or $fields[1] -ne '2') {
            $discardedCount++
            continue
        }
        $writer.WriteLine($line)
        $acceptedCount++
        if ($fields[8] -eq '1' -and $fields[73] -eq '0' -and $fields[75] -eq '0') {
            $usableCount++
        }
    }
}
catch {
    $captureError = $_.Exception.Message
}
finally {
    if ($null -ne $writer) { $writer.Dispose() }
    if ($serial.IsOpen) { $serial.Close() }
    $serial.Dispose()
}

$metadata = [ordered]@{
    point_id = $PointId
    port = $Port
    baud = 921600
    format = '8N1'
    started_utc = $startedUtc.ToString('o')
    completed_utc = [DateTime]::UtcNow.ToString('o')
    csv_path = $csvPath
    accepted_records = $acceptedCount
    usable_records = $usableCount
    requested_usable_records = $FrameCount
    discarded_lines = $discardedCount
    error = $captureError
    reference_status = 'Signal-source settings must be recorded separately before fitting.'
}
if (Test-Path -LiteralPath $recordDirectory) {
    $metadataStream = [System.IO.File]::Open($metadataPath, [System.IO.FileMode]::CreateNew)
    $metadataWriter = [System.IO.StreamWriter]::new($metadataStream, [System.Text.UTF8Encoding]::new($false))
    try { $metadataWriter.WriteLine(($metadata | ConvertTo-Json -Depth 3)) }
    finally { $metadataWriter.Dispose() }
}
$metadata | ConvertTo-Json -Depth 3
if ($null -ne $captureError) { throw $captureError }
if ($usableCount -lt $FrameCount) { throw 'Capture timed out before enough usable records were received.' }
