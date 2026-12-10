// gpu_live.sv: does the whole tiny-gpu serve the last core's loads and stores eventually? The harness of
// gpu_latency.sv (reset for two cycles, the host's start protocol, program memory answering after F cycles and C data
// channels after D) without its monitors, and one liveness property: infinitely often, no lane of core K-1 is
// waiting for a data channel. A lasso that breaks it is a run in which that core waits forever.
//
// live_check is a $live cell (live.il), read after this file replaces the empty module below (read_slang
// --empty-blackboxes, then delete =live_check and read_rtlil live.il): yosys-slang turns no SVA into a $live cell.
`default_nettype none
module live_check(input wire A, input wire EN);
endmodule

module gpu_live #(parameter K = 3, parameter T = 2, parameter C = 1, parameter F = 0, parameter D = 0) (
  input wire           clk,
  input wire           start,
  input wire           dcr_we,
  input wire [7:0]     dcr_data,
  input wire [15:0]    program_mem_read_data,
  input wire [C*8-1:0] data_mem_read_data
);
  reg [1:0] rcount = 2'd0;
  wire      reset  = rcount < 2;
  always @(posedge clk) begin
    if (reset) begin
      rcount <= rcount + 2'd1;
    end
  end

  reg started = 1'b0;
  always @(posedge clk) started <= reset ? 1'b0 : (started || start);
  always @(*) begin
    assume(!(started && !start));
    assume(!(dcr_we && (start || started)));
    assume(dut.program_memory_controller.consumer_write_valid == 0);
  end

  wire           done, pvalid, pready;
  wire [7:0]     paddr;
  wire [C-1:0]   rvalid, rready, wvalid, wready;
  wire [C*8-1:0] raddr, waddr, wdata;

  gpu #(.DATA_MEM_NUM_CHANNELS(C), .NUM_CORES(K), .THREADS_PER_BLOCK(T)) dut (
    .clk(clk), .reset(reset), .start(start), .done(done),
    .device_control_write_enable(dcr_we), .device_control_data(dcr_data),
    .program_mem_read_valid(pvalid), .program_mem_read_address(paddr), .program_mem_read_ready(pready),
    .program_mem_read_data(program_mem_read_data),
    .data_mem_read_valid(rvalid), .data_mem_read_address(raddr), .data_mem_read_ready(rready),
    .data_mem_read_data(data_mem_read_data),
    .data_mem_write_valid(wvalid), .data_mem_write_address(waddr), .data_mem_write_data(wdata),
    .data_mem_write_ready(wready));

  reg [7:0] pwait = 0;
  always @(posedge clk) pwait <= (reset || !pvalid || pready) ? 8'd0 : pwait + 8'd1;
  assign pready = pvalid && pwait == F;

  wire [T-1:0] waiting;
  genvar c, j;
  generate
    for (c = 0; c < C; c = c + 1) begin : channel
      reg [7:0] w = 0;
      wire      busy = rvalid[c] || wvalid[c];
      always @(posedge clk) w <= (reset || !busy || rready[c] || wready[c]) ? 8'd0 : w + 8'd1;
      assign rready[c] = rvalid[c] && w == D;
      assign wready[c] = wvalid[c] && w == D;
    end
    for (j = 0; j < T; j = j + 1) begin : lane
      assign waiting[j] = (dut.cores[K-1].core_lsu_read_valid[j] && !dut.cores[K-1].core_lsu_read_ready[j])
                       || (dut.cores[K-1].core_lsu_write_valid[j] && !dut.cores[K-1].core_lsu_write_ready[j]);
    end
  endgenerate

  live_check served(.A(waiting == 0), .EN(!reset));
endmodule
