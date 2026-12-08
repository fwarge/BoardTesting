# Prepared diagnostic only. Run through the Python wrapper after user approval.
if {![info exists SNAPSHOT_DIR] || ![info exists SNAPSHOT_COUNT]} {
    error "SNAPSHOT_DIR and SNAPSHOT_COUNT are required"
}
if {$SNAPSHOT_COUNT < 1 || $SNAPSHOT_COUNT > 3} {
    error "Only one to three approved halt/read/resume operations are permitted"
}
if {![file isdirectory $SNAPSHOT_DIR]} {
    error "Output directory must already exist"
}
proc c75_read8 {address} {
    mem2array byte_value 8 $address 1
    return $byte_value(0)
}
proc c75_read32 {address} {
    mem2array word_value 32 $address 1
    return $word_value(0)
}
set snapshot_failed 0
for {set frame 0} {$frame < $SNAPSHOT_COUNT} {incr frame} {
    set started [clock milliseconds]
    set capture_code [catch {
        halt 1000
        set ready [c75_read8 0x2000000d]
        set active [c75_read8 0x2000000c]
        set mode [c75_read8 0x20000000]
        set pointer [c75_read32 0x20000014]
        set fs [c75_read32 0x2000001c]
        set sequence [c75_read32 0x2000002c]
        set timestamp [c75_read32 0x20000030]
        set adc_error [c75_read32 0x20000038]
        if {$ready != 1 || $active > 1 || $mode != 1 || $adc_error != 0} {
            error "MCU was not halted in a fully expanded active conventional ADC frame"
        }
        set state [c75_read8 [expr {0x2000000f + $active}]]
        set expected_pointer [expr {0x10000000 + $active * 0x4000}]
        if {$pointer != $expected_pointer || $state != 2 || $fs != 2000000} {
            error "Buffer pointer, active state or sample rate does not match the approved C075 plan"
        }
        set binary_path [file join $SNAPSHOT_DIR [format "frame_%d.bin" $frame]]
        set metadata_path [file join $SNAPSHOT_DIR [format "frame_%d.json" $frame]]
        if {[file exists $binary_path] || [file exists $metadata_path]} {
            error "Existing diagnostic files must not be overwritten"
        }
        dump_image $binary_path $pointer 0x4000
        set metadata [open $metadata_path w]
        puts $metadata [format {{"frame_index":%u,"sample_count":4096,"sample_rate_nominal_hz":%u,"buffer_address":%u,"active_block":%u,"ready":%u,"buffer_state":%u,"measurement_mode":%u,"block_sequence":%u,"block_timestamp_cycles":%u,"adc_error_code":%u}} $frame $fs $pointer $active $ready $state $mode $sequence $timestamp $adc_error]
        close $metadata
    } capture_message]
    # This attempt to resume is unconditional, including invalid-state/read failures.
    set resume_code [catch {resume} resume_message]
    set elapsed [expr {[clock milliseconds] - $started}]
    puts [format "C075_SNAPSHOT_RESUMED index=%d elapsed_ms=%d capture_code=%d resume_code=%d" $frame $elapsed $capture_code $resume_code]
    if {$capture_code != 0 || $resume_code != 0} {
        puts "C075_SNAPSHOT_ERROR capture=$capture_message resume=$resume_message"
        set snapshot_failed 1
        break
    }
    if {$frame + 1 < $SNAPSHOT_COUNT} {sleep 100}
}
if {$snapshot_failed != 0} {error "ADC snapshot incomplete; resume was attempted"}

