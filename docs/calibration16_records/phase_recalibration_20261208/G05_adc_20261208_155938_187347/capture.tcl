set ADCs_ConvData_Ready 0x2000000d
set ADCs_ActiveBlock 0x2000000c
set ADCs_BufferState 0x2000000f
set ADCs_ConvCpltData_Buf 0x20000014
set ADCs_SampleRate_Hz 0x2000001c
set ADCs_BlockSequence 0x2000002c
set ADCs_BlockTimestampCycles 0x20000030
set ADCs_ErrorCode 0x20000038
set ADCs_Frame_Buf 0x10000000
set CurrentMeasurementMode 0x20000000
set FFT_50OhmCalibrationFactor 0x20000070
set ENTRY 0x8005a30
set OUT {D:/desktop/STM32/HAL/STM32F407VET6/BoardTesting/docs/calibration16_records/phase_recalibration_20261208/G05_adc_20261208_155938_187347}
set COUNT 8

proc peek {width address} {
    mem2array values $width $address 1
    return $values(0)
}
set failed 0
for {set i 0} {$i < $COUNT} {incr i} {
    set armed 0
    set pause_start [clock milliseconds]
    set rc [catch {
        halt 1000
        bp $ENTRY 2 hw
        set armed 1
        resume
        wait_halt 1
        set pause_start [clock milliseconds]
        rbp $ENTRY
        set armed 0
        set ready [peek 8 $ADCs_ConvData_Ready]
        set active [peek 8 $ADCs_ActiveBlock]
        set mode [peek 8 $CurrentMeasurementMode]
        set adc_error [peek 32 $ADCs_ErrorCode]
        set fs [peek 32 $ADCs_SampleRate_Hz]
        set seq [peek 32 $ADCs_BlockSequence]
        set cycles [peek 32 $ADCs_BlockTimestampCycles]
        set pointer [peek 32 $ADCs_ConvCpltData_Buf]
        set scale [peek 32 $FFT_50OhmCalibrationFactor]
        if {$mode != 1 || $ready != 1 || $active > 1 || $adc_error != 0 || $fs != 2000000 || $scale != 0x3f800000} {
            error [format "Invalid active measurement mode=%d ready=%d active=%d ADC=%d rate=%d scale=%x" $mode $ready $active $adc_error $fs $scale]
        }
        set state [peek 8 [expr {$ADCs_BufferState+$active}]]
        if {$state != 2 || $pointer != [expr {$ADCs_Frame_Buf+0x4000*$active}]} {
            error "Active ADC buffer pointer or state mismatch"
        }
        set file [file join $OUT [format {frame_%02d.bin} $i]]
        if {[file exists $file]} {error "Existing snapshot"}
        dump_image $file $pointer 0x4000
    } message]
    if {$armed} {catch {rbp $ENTRY} cleanup}
    set resumed [catch {resume} resume_message]
    set ms [expr {[clock milliseconds]-$pause_start}]
    echo [format "FRAME index=%d capture=%d resume=%d pause_ms=%d" $i $rc $resumed $ms]
    if {$rc || $resumed} {
        echo $message
        echo $resume_message
        set failed 1
        break
    }
    echo [format "FRAME_META index=%d sequence=%u cycles=%u address=%08x active=%d fs=%d" $i $seq $cycles $pointer $active $fs]
    sleep 137
}
echo MCU_STATE:[stm32f4x.cpu curstate]
if {$failed} {error "Snapshot session stopped"}
