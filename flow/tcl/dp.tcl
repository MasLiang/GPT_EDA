read_db ./input.odb
source ./routing.tcl
detailed_placement
improve_placement -random_seed 1 -enable_extra_dpl 0
optimize_mirroring
check_placement -verbose
write_db ./out.odb
