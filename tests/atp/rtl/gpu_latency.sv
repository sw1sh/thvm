// gpu_latency.sv: instruction periods of the whole tiny-gpu (src/gpu.sv at the commit run.sh pins: K cores of T
// threads, the dispatcher, the control register and the two memory controllers), proved by SymbiYosys.
//
// Program memory (one channel) answers each request after F waiting cycles and data memory (C channels) after D.
// The host writes the thread count before raising start and holds start; the program words and the data are free.
// The monitor watches each core's own memory ports. Let f be the cycles a core's fetch waited, d the most any lane's
// load or store of that instruction waited, n the core's thread count for its block and R = ceil(n / C). Then:
//
//   - each instruction's period is f + 8, or f + d + 10 for LDR and STR (core_latency.sv in place);
//   - f >= F + 2 and, for LDR and STR, d >= D + 4 + (R - 1)(D + 6): the controller adds two cycles to a fetch, the
//     core's register stage two more to a lane, and lanes past the first C wait for a channel in rounds of D + 6;
//   - when the kernel is one block (thread count at most T) only core 0 runs and these are equalities, so the
//     periods are exactly F + 10 and F + D + 16 + (R - 1)(D + 6);
//   - f <= FH and d <= DH, the parameters each task sets: the most that contention between the cores adds.
//
// K must be at least 2: with one core the program controller has one consumer, and its current_consumer register
// is declared [$clog2(1)-1:0] = [-1:0], which sv2v turns into zero-width part-selects that slang rejects.
`default_nettype none
module gpu_latency #(
  parameter K = 1, parameter T = 2, parameter C = 1, parameter F = 0, parameter D = 0,
  parameter FH = 2, parameter DH = 4, parameter RC = 2
) (
  input wire           clk,
  input wire           start,
  input wire           dcr_we,
  input wire [7:0]     dcr_data,
  input wire [15:0]    program_mem_read_data,
  input wire [C*8-1:0] data_mem_read_data
);
  localparam TB = $clog2(T) + 1;

  // Reset holds for RC cycles. The dispatcher resets the cores a cycle after its own reset, so with RC = 1 a core
  // runs from its power-up state while the memory controllers are already out of reset, and a request it makes
  // then is served after it has been reset: when F >= 2 the answer lands on its first real fetch.
  reg [1:0] rcount = 2'd0;
  wire      reset  = rcount < RC;
  always @(posedge clk) begin
    if (reset) begin
      rcount <= rcount + 2'd1;
    end
  end

  reg started = 1'b0;
  always @(posedge clk) started <= reset ? 1'b0 : (started || start);
  // gpu.sv leaves the program controller's write inputs unconnected (controller.sv never reads its WRITE_ENABLE
  // parameter), so the flow would make them free and invent writes to program memory. They read 0, as in Icarus,
  // where tiny-gpu's own tests run and a condition on the floating value is false.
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

  // The memories: a channel's request held for F (D) cycles is answered in the next.
  reg [7:0] pwait = 0;
  always @(posedge clk) pwait <= (reset || !pvalid || pready) ? 8'd0 : pwait + 8'd1;
  assign pready = pvalid && pwait == F;

  genvar c, i, j;
  generate
    for (c = 0; c < C; c = c + 1) begin : channel
      reg [7:0] w = 0;
      wire      busy = rvalid[c] || wvalid[c];
      always @(posedge clk) w <= (reset || !busy || rready[c] || wready[c]) ? 8'd0 : w + 8'd1;
      assign rready[c] = rvalid[c] && w == D;
      assign wready[c] = wvalid[c] && w == D;
    end

    for (i = 0; i < K; i = i + 1) begin : mon
      wire          fv    = dut.fetcher_read_valid[i];
      wire          fr    = dut.fetcher_read_ready[i];
      wire [15:0]   fd    = dut.fetcher_read_data[i*16 +: 16];
      wire          cres  = dut.core_reset[i];
      wire          cdone = dut.core_done[i];
      wire [TB-1:0] n     = dut.core_thread_count[i*TB +: TB];

      reg        fv_q = 0, seen = 0;
      reg [7:0]  since = 0, fwait = 0;
      reg [15:0] word = 0;
      wire       ask  = fv && !fv_q;
      wire [7:0] fcur = ask ? 8'd0 : fwait;
      always @(posedge clk) begin
        if (reset || cres) begin
          fv_q  <= 1'b0;
          seen  <= 1'b0;
          since <= 8'd0;
          fwait <= 8'd0;
        end else begin
          fv_q <= fv;
          if (ask) begin
            seen  <= 1'b1;
            since <= 8'd1;
          end else if (seen && since != 8'hff) begin
            since <= since + 8'd1;
          end
          fwait <= fcur + (fv && !fr);
          if (fv && fr) begin
            word <= fd;
          end
        end
      end

      wire [7:0] dmax [0:T];
      assign dmax[0] = 8'd0;
      for (j = 0; j < T; j = j + 1) begin : lane
        wire       rv = dut.cores[i].core_lsu_read_valid[j];
        wire       rr = dut.cores[i].core_lsu_read_ready[j];
        wire       wv = dut.cores[i].core_lsu_write_valid[j];
        wire       wr = dut.cores[i].core_lsu_write_ready[j];
        reg  [7:0] w  = 0;
        wire [7:0] cur = ask ? 8'd0 : w;
        always @(posedge clk) begin
          w <= (reset || cres) ? 8'd0 : cur + ((rv && !rr) || (wv && !wr));
        end
        assign dmax[j+1] = dmax[j] > w ? dmax[j] : w;
      end

      wire       is_mem = word[15:12] == 4'b0111 || word[15:12] == 4'b1000;
      wire       is_ret = word[15:12] == 4'b1111;
      wire [7:0] rounds = (n + C - 1) / C;
      wire [7:0] dlo    = D + 4 + (rounds - 1) * (D + 6);
      wire [7:0] period = is_mem ? fwait + dmax[T] + 10 : fwait + 8;

      always @(*) begin
        if (!reset && !cres && seen) begin
          assert(fwait <= FH);
          assert(dmax[T] <= DH);
          if (is_ret) begin
            assert(!ask);
            assert(cdone == (since >= fwait + 7));
          end else begin
            assert(since <= (is_mem ? FH + DH + 10 : FH + 8));
            if (ask) begin
              assert(since == period);
              assert(fwait >= F + 2);
              assert(!is_mem || dmax[T] >= dlo);
              if (dut.thread_count <= T) begin
                assert(fwait == F + 2);
                assert(!is_mem || dmax[T] == dlo);
              end
            end
          end
          cover(ask && is_mem && n == T);
          cover(is_ret && cdone);
          // the controllers serve lower core numbers first, so the last core waits longest
          if (i == K - 1) begin
            cover(ask && fwait == FH);
            cover(ask && is_mem && dmax[T] == DH);
          end
        end
      end
    end
  endgenerate
endmodule
