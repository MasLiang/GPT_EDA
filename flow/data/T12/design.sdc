# Shared experimental boundary for a new training-only, same-PDK macro/no-macro pair.
# Real clock uses the parent MemPool benchmark period. Wishbone native baseline was 20 ns.
current_design mempool_icache
create_clock -name clk_i -period 3.0 [get_ports clk_i]
create_clock -name paired_virtual -period 3.0
set_input_delay -clock paired_virtual 0.6 [all_inputs -no_clocks]
set_output_delay -clock paired_virtual 0.6 [all_outputs]
