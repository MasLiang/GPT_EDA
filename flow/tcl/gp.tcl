# The baseline gets only the physical inputs; the candidate also observes timing.
if {$::env(ARM) eq "Config3"} {
  read_db ./input.odb
  source ./routing.tcl
  global_placement -random_seed 1 -routability_driven -routability_check_overflow 0.24 -routability_target_rc_metric 1.01
  write_db ./out.odb
  exit
}
foreach lib [lsort [glob ./liberty/*.lib]] {read_liberty $lib}
read_db ./input.odb
set block [ord::get_db_block]
if {[$block getName] ne $::env(EXPECTED_TOP)} {error "Frozen case top mismatch"}
read_sdc ./design.sdc
set_cmd_units -time ns
source ./setrc.tcl
source ./routing.tcl
set count 0
foreach c [all_clocks] {
  if {![get_property $c is_virtual]} {
    incr count
    puts "GP_CLOCK_NS [get_property $c period]"
  }
}
if {!$count} {error "No physical clocks"}
puts "GP_LIBERTIES [llength [glob ./liberty/*.lib]]"
if {![llength [find_timing_paths -path_delay max -group_path_count 1]]} {error "No constrained setup path at GP"}
puts "GP_ENDPOINTS [sta::endpoint_count]"
# Keep per-iteration weighted-net counts and timing slacks for observability.
set_debug_level GPL timing 1
set started [clock microseconds]
global_placement -random_seed 1 -routability_driven -routability_check_overflow 0.24 -routability_target_rc_metric 1.01 -timing_driven -keep_resize_below_overflow 0 -timing_driven_net_weight_max 2.5
puts "STAGE0_COMPLETE gp [expr {([clock microseconds] - $started) / 1.0e6}]"
write_db ./out.odb
