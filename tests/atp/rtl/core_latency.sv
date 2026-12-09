// core_latency.sv: the instruction period of tiny-gpu's compute core (src/core.sv at the commit run.sh pins),
// proved from its RTL by SymbiYosys.
//
// Everything the core reads is free: the program words, the data, the block id, the start signal, the thread
// count (1 to T, fixed for the run) and both memories' timing, except that every request is answered by its
// W-th cycle of waiting. Let f be the cycles the core's last fetch waited (valid, not ready) and d the most cycles
// any lane's load or store of that instruction waited. Then the core asks for the next instruction exactly
//
//   f + 8       cycles after asking for one that does not touch memory,
//   f + d + 10  cycles after asking for LDR or STR,
//
// and never again after RET, whose done rises f + 7 cycles after its fetch was asked. With fixed latencies (a
// fetch answered after F waiting cycles, a lane after D) the periods are F + 8 and F + D + 10. core_latency.sby
// proves this for every program by property-directed reachability (an unbounded proof) and covers each case.
`default_nettype none
module core_latency #(parameter T = 2, parameter W = 3) (
  input wire           clk,
  input wire           start,
  input wire [15:0]    program_mem_read_data,
  input wire           pready,
  input wire [T*8-1:0] data_mem_read_data,
  input wire [T-1:0]   rready,
  input wire [T-1:0]   wready,
  input wire [$clog2(T):0] thread_count,
  input wire [7:0]     block_id
);
  reg init = 1'b1;
  always @(posedge clk) init <= 1'b0;
  wire reset = init;

  // A block's thread count and id hold for the whole run.
  reg [$clog2(T):0] thread_count_q;
  reg [7:0]         block_id_q;
  always @(posedge clk) begin
    thread_count_q <= thread_count;
    block_id_q     <= block_id;
  end

  wire           done, pvalid;
  wire [7:0]     paddr;
  wire [T-1:0]   rvalid, wvalid;
  wire [T*8-1:0] raddr, waddr, wdata;

  core #(.THREADS_PER_BLOCK(T)) dut (
    .clk(clk), .reset(reset), .start(start), .done(done), .block_id(block_id), .thread_count(thread_count),
    .program_mem_read_valid(pvalid), .program_mem_read_address(paddr), .program_mem_read_ready(pready),
    .program_mem_read_data(program_mem_read_data),
    .data_mem_read_valid(rvalid), .data_mem_read_address(raddr), .data_mem_read_ready(rready),
    .data_mem_read_data(data_mem_read_data),
    .data_mem_write_valid(wvalid), .data_mem_write_address(waddr), .data_mem_write_data(wdata),
    .data_mem_write_ready(wready));

  // The monitor: cycles since the last fetch request, the word it returned, and how long it and each lane's
  // memory request of that instruction waited.
  reg        pvalid_q = 0, seen = 0;
  reg [7:0]  since = 0, fwait = 0;
  reg [15:0] word = 0;
  wire       ask      = pvalid && !pvalid_q;
  wire [7:0] fcur     = ask ? 8'd0 : fwait;
  wire       fwaiting = pvalid && !pready;
  always @(posedge clk) begin
    pvalid_q <= reset ? 1'b0 : pvalid;
    if (reset) begin
      seen  <= 1'b0;
      since <= 8'd0;
      fwait <= 8'd0;
    end else begin
      if (ask) begin
        seen  <= 1'b1;
        since <= 8'd1;
      end else if (seen && since != 8'hff) begin
        since <= since + 8'd1;
      end
      fwait <= fcur + fwaiting;
      if (pvalid && pready) begin
        word <= program_mem_read_data;
      end
    end
  end

  wire [7:0] dmax [0:T];
  assign dmax[0] = 8'd0;
  genvar i;
  generate
    for (i = 0; i < T; i = i + 1) begin : lane
      reg  [7:0] w = 0;
      wire [7:0] cur     = ask ? 8'd0 : w;
      wire       waiting = (rvalid[i] && !rready[i]) || (wvalid[i] && !wready[i]);
      always @(posedge clk) begin
        w <= reset ? 8'd0 : cur + waiting;
      end
      always @(*) begin
        assume(!(waiting && cur >= W));
      end
      assign dmax[i+1] = dmax[i] > w ? dmax[i] : w;
    end
  endgenerate

  always @(*) begin
    assume(thread_count >= 1 && thread_count <= T);
    if (!init) begin
      assume(thread_count == thread_count_q && block_id == block_id_q);
    end
    assume(!(fwaiting && fcur >= W));
  end

  wire       is_mem = word[15:12] == 4'b0111 || word[15:12] == 4'b1000;
  wire       is_ret = word[15:12] == 4'b1111;
  wire [7:0] period = is_mem ? fwait + dmax[T] + 10 : fwait + 8;

  always @(*) begin
    if (!reset && seen) begin
      if (is_ret) begin
        assert(!ask);
        assert(done == (since >= fwait + 7));
      end else begin
        assert(since <= (is_mem ? 2 * W + 10 : W + 8));
        if (ask) begin
          assert(since == period);
        end
      end
      cover(ask && is_mem && fwait == W && dmax[T] == W);
      cover(ask && is_mem && fwait == 0 && dmax[T] == 0 && thread_count == T);
      cover(ask && !is_mem && fwait == 1);
      cover(is_ret && done);
    end
  end
endmodule
