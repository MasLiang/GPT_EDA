# Controller-only flow. The placement under evaluation is its only variable input.
proc stage {name} { puts "PR_STAGE $name"; puts "PR_CLOCK $name [clock microseconds]"; flush stdout }
proc metric {key value} { puts "PR_VALUE $key $value"; flush stdout }
proc count_check {index} {
  set flags {0 0 0 0 0 0 0}
  lset flags $index 1
  set total 0
  foreach group [sta::check_timing_cmd {*}$flags] { incr total [expr {[llength $group]-1}] }
  return $total
}
# Standard-cell geometry is counted using physical LEF masters. Classification
# uses the loaded Liberty for the design, independently of inserted name prefixes.
proc inventory {label} {
  set block [ord::get_db_block]
  set scale [$block getDbUnitsPerMicron]
  set channel [open "./inventory_${label}.tsv" w]
  puts $channel "instance\tmaster\tbuffer\tinverter\tarea_dbu2"
  foreach inst [$block getInsts] {
    set master [$inst getMaster]
    if {![string match CORE* [$master getType]]} {continue}
    set name [$master getName]
    if {![info exists traits($name)]} {
      set matches [get_lib_cells -quiet */$name]
      set buf 0
      set inv 0
      foreach libcell $matches {
        if {[$libcell is_buffer]} {set buf 1}
        if {[$libcell is_inverter]} {set inv 1}
      }
      set traits($name) [list $buf $inv [expr {wide([$master getWidth])*[$master getHeight]}]]
    }
    puts $channel "[$inst getName]\t$name\t[join $traits($name) \t]"
  }
  close $channel
  metric inventory_dbu_per_um $scale
}

stage INPUT
foreach lib [lsort [glob ./liberty/*.lib]] { read_liberty $lib }
read_db ./design.odb
set block [ord::get_db_block]
if {[$block getName] ne $::env(EXPECTED_TOP)} {error "input top does not match frozen design"}
read_sdc ./design.sdc
set_cmd_units -time ns
source ./setrc.tcl
source ./routing.tcl
if {![llength [all_clocks]]} { error "no SDC clocks" }

inventory before_cts
stage CTS
check_placement -verbose
repair_clock_inverters
clock_tree_synthesis -sink_clustering_enable -repair_clock_nets -buf_list [list $::env(CTS_BUF)]
detailed_placement
check_placement -verbose
set_propagated_clock [all_clocks]
set real_clocks 0
set propagated 0
foreach c [all_clocks] {
  if {[get_property $c is_virtual]} {continue}
  incr real_clocks
  if {[get_property $c is_propagated]} {incr propagated}
  metric clock_period_ns [get_property $c period]
}
metric clock_count $real_clocks
metric propagated_clock_count $propagated

stage REPAIR
inventory after_cts
estimate_parasitics -placement
repair_design
detailed_placement
check_placement -verbose
inventory after_design
estimate_parasitics -placement
repair_timing -setup
detailed_placement
check_placement -verbose
inventory after_setup
estimate_parasitics -placement
repair_timing -hold
detailed_placement
check_placement -verbose
inventory after_hold

stage GRT
global_route -allow_congestion -verbose -congestion_iterations 50
stage DRT
detailed_route -or_seed 1 -verbose 1 -droute_end_iter $::env(DRT_CAP) -output_drc ./drc.rpt
metric final_drc [detailed_route_num_drvs]
set connected [design_is_routed -verbose]
metric connected $connected
write_db ./post_drt.odb
if {!$connected} { stage END; exit 0 }

inventory final
stage RCX
define_process_corner -ext_model_index 0 X
extract_parasitics -ext_model_file ./rcx.rules
write_spef ./design.spef
if {[file size ./design.spef]==0} {error "empty SPEF"}
read_spef ./design.spef
report_parasitic_annotation -report_unannotated > ./annotation.rpt
# Correlate SPEF D_NETs to the actual signal nets that contain detailed wiring.
set names [open ./routed_nets.txt w]
foreach net [$block getNets] {
  if {[$net getSigType] in {POWER GROUND} || [$net getWire] eq "NULL"} {continue}
  puts $names [$net getName]
}
close $names
# OpenSTA includes floating output pins among unannotated drivers. Record their physical
# connectivity separately, so an active, unannotated driver cannot look like a dangling pin.
set pins [open ./driver_loads.tsv w]
foreach inst [$block getInsts] {
  foreach iterm [$inst getITerms] {
    if {[$iterm getIoType] ni {OUTPUT INOUT} || [$iterm getSigType] in {POWER GROUND}} {continue}
    set net [$iterm getNet]
    set count 0
    if {$net ne "NULL"} {set count [expr {[$net getITermCount]+[$net getBTermCount]}]}
    puts $pins "[string trimleft [$inst getName] /]/[[$iterm getMTerm] getName]\t$count"
  }
}
foreach bterm [$block getBTerms] {
  if {[$bterm getIoType] ni {INPUT INOUT} || [$bterm getSigType] in {POWER GROUND}} {continue}
  set net [$bterm getNet]
  set count 0
  if {$net ne "NULL"} {set count [expr {[$net getITermCount]+[$net getBTermCount]}]}
  puts $pins "[$bterm getName]\t$count"
}
close $pins
stage STA
metric endpoint_count [sta::endpoint_count]
foreach {index key} {0 missing_input_delays 1 missing_output_delays 2 multiple_clock_pins 3 unclocked_pins 4 unconstrained_endpoints 5 timing_loops 6 invalid_generated_clocks} {
  metric $key [count_check $index]
}
check_setup -verbose > ./check_setup.rpt
foreach {kind sense} {setup max hold min} {
  set found [find_timing_paths -path_delay $sense -group_path_count 1]
  metric ${kind}_paths_found [llength $found]
  if {[llength $found]} {
    metric ${kind}_ws_ns [expr {1.0e9*[sta::worst_slack_cmd $sense]}]
    metric ${kind}_tns_ns [expr {1.0e9*[sta::total_negative_slack_cmd $sense]}]
    metric ${kind}_violating_endpoints [sta::endpoint_violation_count $sense]
    report_checks -path_delay $sense -format full_clock_expanded -digits 5 > ./${kind}_path.rpt
  }
}
foreach {key cmd} {slew max_slew_violation_count capacitance max_capacitance_violation_count fanout max_fanout_violation_count} {
  # Check slack is +INF when this check has no eligible constrained pins.
  set check_slack [sta::max_${key}_check_slack]
  set defined [expr {abs($check_slack)<1e29}]
  metric ${key}_defined $defined
  if {$defined} {metric ${key}_violations [sta::$cmd]}
}
stage END
