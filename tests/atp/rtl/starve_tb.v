// starve_tb.v: a run of the whole tiny-gpu in which the last core waits forever. K cores of T threads, C data
// channels, memories that answer at once (F = D = 0, as gpu_live.sv's tasks), K*T threads so each core runs one
// block, and program memory that answers every fetch with LDR R0, R0. After N cycles it prints, per core, the lanes'
// loads served and the longest wait of a lane. With K = 3, T = 2 and C = 1, cores 0 and 1 keep the one channel
// busy and core 2 is never served; with K = 2 every core is.
`timescale 1ns/1ns
module starve_tb #(parameter K = 3, parameter T = 2, parameter C = 1, parameter N = 5000);
  reg           clk = 0, reset = 1, start = 0, dcr_we = 0;
  reg  [7:0]    dcr_data = 0;
  wire          done, pvalid;
  wire [7:0]    paddr;
  wire [C-1:0]  rvalid, wvalid;
  wire [C*8-1:0] raddr, waddr, wdata;

  gpu #(.DATA_MEM_NUM_CHANNELS(C), .NUM_CORES(K), .THREADS_PER_BLOCK(T)) dut (
    .clk(clk), .reset(reset), .start(start), .done(done),
    .device_control_write_enable(dcr_we), .device_control_data(dcr_data),
    .program_mem_read_valid(pvalid), .program_mem_read_address(paddr), .program_mem_read_ready(pvalid),
    .program_mem_read_data(16'h7000),
    .data_mem_read_valid(rvalid), .data_mem_read_address(raddr), .data_mem_read_ready(rvalid),
    .data_mem_read_data({C{8'd0}}),
    .data_mem_write_valid(wvalid), .data_mem_write_address(waddr), .data_mem_write_data(wdata),
    .data_mem_write_ready(wvalid));

  always #1 clk = ~clk;

  integer served [0:K-1], longest [0:K-1], cur [0:K*T-1], i;
  initial begin
    for (i = 0; i < K; i = i + 1) begin
      served[i] = 0;
      longest[i] = 0;
    end
    for (i = 0; i < K*T; i = i + 1) begin
      cur[i] = 0;
    end
    // inputs change on the falling edge, away from the flops' sampling
    repeat (2) @(negedge clk);
    reset = 0;
    dcr_we = 1;
    dcr_data = K*T;
    @(negedge clk);
    dcr_we = 0;
    start = 1;
    repeat (N) @(posedge clk);
    for (i = 0; i < K; i = i + 1) begin
      $display("core %0d: %0d loads served, longest lane wait %0d", i, served[i], longest[i]);
    end
    $finish;
  end

  genvar gi, gj;
  generate
    for (gi = 0; gi < K; gi = gi + 1) begin : core
      for (gj = 0; gj < T; gj = gj + 1) begin : lane
        // the core's own LSU ports, as gpu_latency.sv's monitor watches them
        wire v = dut.cores[gi].core_lsu_read_valid[gj] || dut.cores[gi].core_lsu_write_valid[gj];
        wire r = dut.cores[gi].core_lsu_read_ready[gj] || dut.cores[gi].core_lsu_write_ready[gj];
        always @(posedge clk) begin
          if (!reset) begin
            if (v && !r) begin
              cur[gi*T+gj] = cur[gi*T+gj] + 1;
            end else begin
              if (v) begin
                served[gi] = served[gi] + 1;
              end
              cur[gi*T+gj] = 0;
            end
            if (cur[gi*T+gj] > longest[gi]) begin
              longest[gi] = cur[gi*T+gj];
            end
          end
        end
      end
    end
  endgenerate
endmodule
