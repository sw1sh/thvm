// The statements prove.sh hands to ABC.  Output `o` interleaves two words that must be equal: o[2i] and o[2i + 1].
module pairs #(parameter W = 32) (input logic [W-1:0] x, y, output logic [2*W-1:0] o);
    for (genvar i = 0; i < W; i++) begin : g_pair
        assign o[2*i]     = x[i];
        assign o[2*i + 1] = y[i];
    end
endmodule

// The unit as the tensor core instantiates it, with flat ports.
module unit #(parameter LAT = 4, parameter LM = 0) (
    input  logic        clk,
    input  logic [63:0] a, b,
    input  logic [31:0] c,
    input  logic [4:0]  fmt,
    input  logic [3:0]  on,
    output logic [31:0] d
);
    localparam R = VX_tcu_pkg::TCU_MAX_ELT_RATIO;
    logic [2*R-1:0] vld;
    for (genvar i = 0; i < 2*R; i++) begin : g_vld
        assign vld[i] = on[i / (R / 2)];
    end
    VX_tcu_fedp_tfr #(.N(2), .LATENCY(LAT), .LANE_MASK(LM)) dut (
        .clk(clk), .reset(1'b0), .enable(1'b1), .vld_mask(vld), .fmt_s(fmt), .fmt_d(5'd0), .a_row(a), .b_col(b), .c_val(c), .d_val(d));
endmodule

// value: after LAT cycles the unit shows the contract's value of the inputs, whatever its registers held and whatever
// enters in the cycles between.
module value #(parameter LAT = 4, parameter LM = 0, parameter BF16 = 0, parameter A = 24) (
    input  logic        clk,
    input  logic [63:0] a, b,
    input  logic [31:0] c,
    input  logic [3:0]  on,
    output logic [63:0] o
);
    logic [163:0] h [LAT];
    always_ff @(posedge clk) begin
        h[0] <= {on, c, b, a};
        for (int i = 1; i < LAT; i++) begin
            h[i] <= h[i-1];
        end
    end
    logic [31:0] x, y;
    unit #(.LAT(LAT), .LM(LM)) u (.clk(clk), .a(a), .b(b), .c(c), .fmt(BF16 ? 5'd3 : 5'd2), .on(LM ? on : 4'hf), .d(x));
    fedp_contract #(.T(4), .A(A), .BF16(BF16), .ONES(1)) k (
        .a(h[LAT-1][63:0]), .b(h[LAT-1][127:64]), .c(h[LAT-1][159:128]), .on(LM ? h[LAT-1][163:160] : 4'hf), .d(y));
    pairs p (.x(x), .y(y), .o(o));
endmodule

// timing: two units that agree on the inputs of the first cycle, and on nothing else, agree LAT cycles later.
module timing #(parameter LAT = 4, parameter LM = 0) (
    input  logic         clk,
    input  logic [168:0] same, x, y,
    output logic [63:0]  o
);
    logic first = 1'b1;
    always_ff @(posedge clk) begin
        first <= 1'b0;
    end
    logic [168:0] ix, iy;
    assign ix = first ? same : x;
    assign iy = first ? same : y;
    logic [31:0] dx, dy;
    unit #(.LAT(LAT), .LM(LM)) ux (
        .clk(clk), .a(ix[63:0]), .b(ix[127:64]), .c(ix[159:128]), .fmt(ix[164:160]), .on(ix[168:165]), .d(dx));
    unit #(.LAT(LAT), .LM(LM)) uy (
        .clk(clk), .a(iy[63:0]), .b(iy[127:64]), .c(iy[159:128]), .fmt(iy[164:160]), .on(iy[168:165]), .d(dy));
    pairs p (.x(dx), .y(dy), .o(o));
endmodule

module mul (input logic [10:0] a, b, output logic [43:0] o);
    logic [21:0] x, y;
    VX_tcu_tfr_wmul #(.N(11)) u (.clk(1'b0), .enable(1'b1), .a(a), .b(b), .p(x));
    assign y = a * b;
    pairs #(.W(22)) p (.x(x), .y(y), .o(o));
endmodule

// csa42: one column of a 4:2 compressor.  With m the carry between columns, the four operand bits and the carry in are
// worth the sum bit, the carry bit and the carry out.  Times 2^i and added over the columns below 30, the m cancel and
// a + b + c + d = sum + carry mod 2^30.
module csa42 #(parameter N = 30) (input logic [N-1:0] a, b, c, d, output logic [181:0] o);
    logic [N+1:0] s, k;
    VX_csa_42 #(.N(N), .WIDTH_O(N + 2)) u (.a(a), .b(b), .c(c), .d(d), .sum(s), .carry(k));
    logic [30:0] m;
    assign m[0] = 1'b0;
    logic [90:0] x, y;
    for (genvar i = 0; i < 30; i++) begin : g_col
        assign m[i+1] = (a[i] & b[i]) | (a[i] & c[i]) | (b[i] & c[i]);
        if (i < 29) begin : g_full
            assign x[3*i +: 3] = 3'(a[i]) + 3'(b[i]) + 3'(c[i]) + 3'(d[i]) + 3'(m[i]);
            assign y[3*i +: 3] = 3'(s[i]) + {1'b0, k[i+1], 1'b0} + {1'b0, m[i+1], 1'b0};
        end else begin : g_last   // what leaves column 29 is a multiple of 2^30
            assign x[3*i +: 3] = 3'(a[i] ^ b[i] ^ c[i] ^ d[i] ^ m[i]);
            assign y[3*i +: 3] = 3'(s[i]);
        end
    end
    assign x[90] = 1'b0;
    assign y[90] = k[0];
    pairs #(.W(91)) p (.x(x), .y(y), .o(o));
endmodule

// tree: the accumulator's tree wires its compressors to every operand once.
module tree (input logic [5:0][29:0] v, output logic [59:0] o);
    logic [29:0] s, k;
    VX_csa_tree #(.N(6), .W(30), .S(30)) u (.operands(v), .sum(s), .carry(k));
    pairs #(.W(30)) p (.x(s + k), .y(v[0] + v[1] + v[2] + v[3] + v[4] + v[5]), .o(o));
endmodule

// acc: past the tree, the accumulator returns sign and magnitude of the sum of the tree's two outputs.
module acc (input logic [4:0][29:0] v, input logic [4:0] st, ng, output logic [63:0] o);
    logic [29:0] mag, r;
    logic        neg, sticky;
    VX_tcu_tfr_acc #(.N(5), .WO(30)) u (.clk(1'b0), .enable(1'b1), .valid_in(1'b1), .req_id(32'd0), .sigs_in(v), .sticky_in(st),
        .fp_negs(ng), .sig_out(mag), .sign_out(neg), .sticky_out(sticky));
    assign r = v[0] + v[1];
    pairs p (.x({sticky, neg, mag}), .y({|st, r[29], r[29] ? -r : r}), .o(o));
endmodule

module count (input logic [4:0] v, output logic [5:0] o);
    logic [2:0] n;
    VX_popcount #(.N(5)) u (.data_in(v), .data_out(n));
    pairs #(.W(3)) p (.x(n), .y(3'(v[0]) + 3'(v[1]) + 3'(v[2]) + 3'(v[3]) + 3'(v[4])), .o(o));
endmodule

// sum: the exact sum is the one a hardware adder forms; for a solver of words, not bits.
module sum (input logic [4:0] s, input logic [4:0][25:0] q, output logic bad);
    logic [29:0] mx, my;
    logic        nx, ny;
    fedp_sum            x (.s(s), .q(q), .neg(nx), .mag(mx));
    fedp_sum #(.ONES(1)) y (.s(s), .q(q), .neg(ny), .mag(my));
    assign bad = {nx, mx} != {ny, my};
endmodule

// For the evaluator: the contract alone.
module spec16 (input logic [63:0] a, b, input logic [31:0] c, output logic [31:0] d);
    fedp_contract k (.a(a), .b(b), .c(c), .on(4'hf), .d(d));
endmodule
module specbf (input logic [63:0] a, b, input logic [31:0] c, output logic [31:0] d);
    fedp_contract #(.BF16(1)) k (.a(a), .b(b), .c(c), .on(4'hf), .d(d));
endmodule
