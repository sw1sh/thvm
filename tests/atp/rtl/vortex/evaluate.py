"""evaluate.py RTL.aig SPEC16.aig SPECBF.aig MUL.aig: run netlists on chosen and random inputs, many at once.

The unit's own netlist (from the RTL, multipliers and adder trees included) and the contract's (contract.sv) are both
compared with section 2.2 of the design document computed in exact rationals here, so a mistake in contract.sv shows
up without a solver.  MUL.aig, the pairs of lemma `mul`, is run on all 2^22 operand pairs, which proves it.
"""
import random
import sys
from fractions import Fraction as F


class Netlist:
    """An and-inverter graph in the binary AIGER format, evaluated bit-parallel on Python integers."""

    def __init__(self, path):
        data = open(path, 'rb').read()
        self.pos = data.index(b'\n') + 1
        head = data[:self.pos].split()
        assert head[0] == b'aig', head
        self.m, self.i, self.l, self.o, self.a = map(int, head[1:6])
        assert all(int(x) == 0 for x in head[6:])
        self.data = data
        self.next = [int(self.line().split()[0]) for _ in range(self.l)]
        self.out = [int(self.line()) for _ in range(self.o)]
        self.ands = []
        for k in range(self.a):
            lhs = 2 * (self.i + self.l + k + 1)
            r0 = lhs - self.delta()
            self.ands.append((r0, r0 - self.delta()))
        self.names = {}
        for line in data[self.pos:].decode().split('\n'):
            if line == 'c':
                break
            if line[:1] in ('i', 'o') and ' ' in line:
                key, name = line.split(' ', 1)
                self.names[name] = (key[0], int(key[1:]))

    def line(self):
        end = self.data.index(b'\n', self.pos)
        out = self.data[self.pos:end]
        self.pos = end + 1
        return out

    def delta(self):
        x = s = 0
        while True:
            b = self.data[self.pos]
            self.pos += 1
            x |= (b & 127) << s
            s += 7
            if b < 128:
                return x

    def step(self, inputs, state, full):
        v = [0] + inputs + state
        for p, q in self.ands:
            x = v[p >> 1] ^ full if p & 1 else v[p >> 1]
            v.append(x & (v[q >> 1] ^ full if q & 1 else v[q >> 1]))
        get = lambda z: v[z >> 1] ^ full if z & 1 else v[z >> 1]
        return [get(z) for z in self.out], [get(z) for z in self.next]

    def run(self, words, count, cycles=0, seed=0):
        """Drive the ports in words = {port: (width, values)} for cycles + 1 steps from a random state."""
        full = (1 << count) - 1
        inputs = [0] * self.i
        for port, (width, values) in words.items():
            for b in range(width):
                bits = int(''.join('1' if x >> b & 1 else '0' for x in reversed(values)), 2)
                inputs[self.names[f'{port}[{b}]'][1]] = bits
        r = random.Random(seed)
        state = [r.getrandbits(count) for _ in range(self.l)]
        for _ in range(cycles + 1):
            out, state = self.step(inputs, state, full)
        columns = [bin(x | 1 << count)[3:][::-1] for x in out]
        order = [self.names[f'd[{b}]'][1] for b in range(32)]
        return [sum((columns[k][n] == '1') << b for b, k in enumerate(order)) for n in range(count)]


FORMATS = {'fp16': (5, 10), 'bf16': (8, 7), 'fp32': (8, 23)}


def value(x, fmt):
    """(sign, class, exact value, exponent its fields name) of the pattern x."""
    eb, mb = FORMATS[fmt]
    s, e, f = x >> (eb + mb), x >> mb & (1 << eb) - 1, x & (1 << mb) - 1
    bias = (1 << eb - 1) - 1
    if e == (1 << eb) - 1:
        return s, 'nan' if f else 'inf', None, e - bias
    return s, 'num', (-1) ** s * F((e > 0) << mb | f) * F(2) ** (max(e, 1) - bias - mb), max(e, 1) - bias


def round32(v, lost=False):
    if v == 0:
        return 0
    s, v = v < 0, abs(v)
    k = v.numerator.bit_length() - v.denominator.bit_length()
    k = max(k if F(2) ** k <= v else k - 1, -126)
    q = v / F(2) ** (k - 23)
    n = q.numerator // q.denominator
    r = q - n
    n += r > F(1, 2) or r == F(1, 2) and (lost or n & 1)
    return s << 31 | min((k + 126 << 23) + n, 0x7f800000)


def contract(a, b, c, fmt, window=24):
    """Section 2.2: cut each term window bits below the largest exponent, add, round once."""
    terms, signs, nan = [], set(), False
    for x, y in zip(a, b):
        (sx, cx, vx, ex), (sy, cy, vy, ey) = value(x, fmt), value(y, fmt)
        if 'nan' in (cx, cy) or cx == 'inf' and vy == 0 or cy == 'inf' and vx == 0:
            nan = True
        elif 'inf' in (cx, cy):
            signs.add(sx ^ sy)
        elif vx * vy:
            terms.append((vx * vy, ex + ey))
    s, k, v, e = value(c, 'fp32')
    nan |= k == 'nan'
    if k == 'inf':
        signs.add(s)
    elif k == 'num' and v:
        terms.append((v, e))
    if nan or len(signs) == 2:
        return 0x7fc00000
    if signs:
        return signs.pop() << 31 | 0x7f800000
    if not terms:
        return 0
    unit = F(2) ** (max(e for _, e in terms) - window)
    total, lost = 0, False
    for v, _ in terms:
        q = abs(v) / unit
        n = q.numerator // q.denominator
        lost |= n != q
        total += -n if v < 0 else n
    return round32(total * unit, lost)


def exact(a, b, c, fmt):
    return sum(value(x, fmt)[2] * value(y, fmt)[2] for x, y in zip(a, b)) + value(c, 'fp32')[2]


def bounded(a, b, c, d, fmt):
    """|d - exact| over 2^-24 times the sum of the terms' magnitudes, None outside FusedDotProduct.wl's hypotheses."""
    factors = [value(x, fmt) for x in a + b] + [value(c, 'fp32')]
    if any(k != 'num' or v and abs(v) < F(2) ** (-14 if fmt == 'fp16' and i < 8 else -126) for i, (_, k, v, _) in enumerate(factors)):
        return None
    y = exact(a, b, c, fmt)
    size = sum(abs(factors[k][2] * factors[k + 4][2]) for k in range(4)) + abs(factors[8][2])
    if value(d, 'fp32')[1] != 'num' or abs(y) < F(2) ** -125:
        return None
    return abs(value(d, 'fp32')[2] - y) / size * 2 ** 24


def draw(r, fmt):
    eb, mb = FORMATS[fmt]
    top = (1 << eb) - 1
    e = r.choice([0, 0, 1, r.randrange(top), r.randrange(top), r.randrange(top), r.randrange(1, 6), top if r.random() < .05 else 2])
    return r.getrandbits(1) << (eb + mb) | e << mb | r.choice([0, 1, (1 << mb) - 1, r.getrandbits(mb), r.getrandbits(mb), r.getrandbits(mb)])


def near(r, a, b, fmt):
    """An fp32 close to minus the largest product, for cancellation, or a random one."""
    vs = [value(x, fmt)[2] * value(y, fmt)[2] for x, y in zip(a, b) if value(x, fmt)[1] == value(y, fmt)[1] == 'num']
    kind = r.randrange(3)
    if kind and any(vs):
        x = round32(-max(vs, key=abs) * F(r.choice([1, 1, 2, 3]), r.choice([1, 2, 1 << 20, 1 << 24, 1 << 26])))
        return (x ^ r.getrandbits(4)) & 0xffffffff if kind == 1 and x & 0x7f800000 != 0x7f800000 else x
    return draw(r, 'fp32')


def main(rtl, spec16, specbf, mul):
    r = random.Random(7)
    unit, specs = Netlist(rtl), {'fp16': Netlist(spec16), 'bf16': Netlist(specbf)}
    print(f'unit: {unit.a} and gates, {unit.l} registers')
    ok = True
    pack = lambda v: sum(x << 16 * k for k, x in enumerate(v))
    chosen = [([1, 0, 0, 0], [1, 0, 0, 0], c) for c in (0x257fffff, 0xa57fffff)] + [([1, 0, 0, 0], [0x3c00, 0, 0, 0], 0x2c7fffff)]
    # every cut and the rounding in one direction: 1 + 2^-23 less 1.999 2^-24 and three times 1.999 2^-25
    chosen.append(([0x17ff, 0x13ff, 0x13ff, 0x13ff], [0x8400] * 4, 0x3f800001))
    for fmt, code in (('fp16', 2), ('bf16', 3)):
        cases = list(chosen) if fmt == 'fp16' else []
        while len(cases) < 40000:
            a, b = [draw(r, fmt) for _ in range(4)], [draw(r, fmt) for _ in range(4)]
            if r.random() < .3:
                for k in r.sample(range(4), r.randrange(1, 4)):
                    a[k] = 0
            cases.append((a, b, near(r, a, b, fmt)))
        n = len(cases)
        want = [contract(*t, fmt) for t in cases]
        words = {'a': (64, [pack(t[0]) for t in cases]), 'b': (64, [pack(t[1]) for t in cases]), 'c': (32, [t[2] for t in cases])}
        got = {'contract.sv': specs[fmt].run(words, n), 'RTL': unit.run({**words, 'fmt': (5, [code] * n), 'on': (4, [15] * n)}, n, LAT)}
        for who, values in got.items():
            bad = [k for k in range(n) if values[k] != want[k]]
            ok &= not bad
            print(f'{fmt}: {who} differs from the exact contract on {len(bad)} of {n} inputs')
            for k in bad[:3]:
                print('  ', [hex(x) for x in cases[k][0] + cases[k][1]], hex(cases[k][2]), 'gives', hex(values[k]), 'not', hex(want[k]))
        kinds = [value(x, 'fp32')[1] for x in want]
        print(f'{fmt}: results {kinds.count("num")} finite ({sum(0 < x & 0x7fffffff < 0x800000 for x in want)} subnormal), {kinds.count("inf")} infinite, {kinds.count("nan")} NaN')
        ratios = [x for x in (bounded(*t, d, fmt) for t, d in zip(cases, got['RTL'])) if x is not None]
        ok &= max(ratios) <= 5
        print(f'{fmt}: largest error {float(max(ratios)):.4f} times 2^-24 A on the {len(ratios)} inputs without subnormal factors (proved bound 5)')
        if fmt == 'fp16':
            for k, t in enumerate(chosen):
                x, y = value(got['RTL'][k], 'fp32')[2], exact(*t, fmt)
                print(f'RTL: a = {t[0][0]:#06x}, b = {t[1][0]:#06x}, c = {t[2]:#010x} gives {got["RTL"][k]:#010x}, rounded sum {round32(y):#010x}, relative error {float(abs(x - y) / abs(y)):.4f}')
    net = Netlist(mul)
    full, bad = (1 << 2048 * 32) - 1, 0
    period = lambda k: sum(((1 << (1 << k)) - 1) << (1 << k) << j for j in range(0, 1 << 16, 2 << k)) if k < 16 else None
    low = [period(k) for k in range(16)]
    index = [net.names[f'{p}[{b}]'][1] for p in 'ab' for b in range(11)]
    for high in range(64):
        inputs = [0] * net.i
        for k, z in enumerate(index):
            inputs[z] = low[k] if k < 16 else full * (high >> (k - 16) & 1)
        out, _ = net.step(inputs, [], full)
        order = [net.names[f'o[{b}]'][1] for b in range(net.o)]
        bad += sum(bin(out[order[2 * b]] ^ out[order[2 * b + 1]]).count('1') for b in range(net.o // 2))
    ok &= bad == 0
    print(f'mul: {bad} wrong bits over all 2^22 operand pairs')
    print('EVALUATE', 'ok' if ok else 'FAILED')
    return 0 if ok else 1


if __name__ == '__main__':
    LAT = int(sys.argv[5]) if len(sys.argv) > 5 else 4
    sys.exit(main(*sys.argv[1:5]))
