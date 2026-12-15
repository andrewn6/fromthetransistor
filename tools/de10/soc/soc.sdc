create_clock -name clk50 -period 20.000 [get_ports clk50]
derive_clock_uncertainty

# slow pins, not timed against the clock
set_false_path -from [get_ports {key0_n uart_rx sd_miso}]
set_false_path -to [get_ports {uart_tx sd_cs sd_mosi sd_sclk led[*]}]
