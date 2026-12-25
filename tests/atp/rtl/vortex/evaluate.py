"""Run netlists on chosen and random inputs, many at once.

evaluate.py N LATENCY UNIT.aig FORMAT=SPEC.aig ...: the unit's own netlist (from the RTL, multipliers and adder trees
included) and the contract's (contract.sv) are both compared with sections 2.2 and 3.2 of the design document computed
in exact rationals here, so a mistake in contract.sv shows up without a solver.

evaluate.py mul MUL.aig ...: the pairs of lemma `mul`, run on all pairs of operands, which proves it.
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


FORMATS = {'fp16': (5, 10), 'bf16': (8, 7), 'fp8': (4, 3), 'bf8': (5, 2), 'fp32': (8, 23)}
CODES = {'fp16': 2, 'bf16': 3, 'fp8': 4, 'bf8': 5, 'int8': 17, 'uint8': 18}   # Vortex's


def bits(fmt):
    return 16 if fmt[-2:] == '16' else 8


def value(x, fmt):
    """(sign, class, exact value, exponent its fields name) of the pattern x."""
    eb, mb = FORMATS[fmt]
    s, e, f = x >> (eb + mb), x >> mb & (1 << eb) - 1, x & (1 << mb) - 1
    bias = (1 << eb - 1) - 1
    if e == (1 << eb) - 1 and (fmt != 'fp8' or f == 7):     # FP8 is E4M3: its largest exponent holds numbers and a NaN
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


def lane(products):
    """The two 8-bit products (value, exponent) of a lane as one term: section 3.2's 24-bit adder, halved."""
    (v0, x0), (v1, x1) = products
    if not v0 and not v1 or x0 == x1 and v0 == -v1:
        return None
    (v, x), (w, _) = products if v0 and (not v1 or x0 >= x1) else products[::-1]
    unit = F(2) ** (x - 22)
    q = abs(w) / unit
    total = v / unit + (q.numerator // q.denominator) * (-1 if w < 0 else 1)
    return (abs(total.numerator) // 2) * 2 * unit * (-1 if total < 0 else 1), x + 1


def contract(a, b, c, fmt, window=24):
    """Cut each term window bits below the largest exponent, add, round once; integers modulo 2^32."""
    if fmt in ('int8', 'uint8'):
        signed = lambda x: x - 256 if fmt == 'int8' and x > 127 else x
        return (c + sum(signed(x) * signed(y) for x, y in zip(a, b))) % 2 ** 32
    products, signs, nan = [], set(), False
    for x, y in zip(a, b):
        (sx, cx, vx, ex), (sy, cy, vy, ey) = value(x, fmt), value(y, fmt)
        products.append((F(0), 0))
        if 'nan' in (cx, cy) or cx == 'inf' and vy == 0 or cy == 'inf' and vx == 0:
            nan = True
        elif 'inf' in (cx, cy):
            signs.add(sx ^ sy)
        else:
            products[-1] = vx * vy, ex + ey
    s, k, v, e = value(c, 'fp32')
    nan |= k == 'nan'
    if k == 'inf':
        signs.add(s)
    if nan or len(signs) == 2:
        return 0x7fc00000
    if signs:
        return signs.pop() << 31 | 0x7f800000
    if bits(fmt) == 8:
        terms = [t for t in map(lane, zip(products[::2], products[1::2])) if t]
    else:
        terms = [t for t in products if t[0]]
    terms += [(v, e)] if v else []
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


def size_of(a, b, c, fmt):
    return sum(abs(value(x, fmt)[2] * value(y, fmt)[2]) for x, y in zip(a, b)) + abs(value(c, 'fp32')[2])


def bounded(a, b, c, d, fmt):
    """|d - exact| over 2^-24 times the sum of the products' and c's magnitudes, None outside the bound's hypotheses."""
    factors = [value(x, fmt) for x in a + b] + [value(c, 'fp32')]
    least = [F(2) ** (2 - 2 ** (FORMATS[fmt][0] - 1))] * len(a + b) + [F(2) ** -126]
    if any(k != 'num' or v and abs(v) < m for (_, k, v, _), m in zip(factors, least)):
        return None
    y = exact(a, b, c, fmt)
    if value(d, 'fp32')[1] != 'num' or abs(y) < F(2) ** -125:
        return None
    return abs(value(d, 'fp32')[2] - y) / size_of(a, b, c, fmt) * 2 ** 24


def draw(r, fmt):
    if fmt in ('int8', 'uint8'):
        return r.choice([0, 1, 127, 128, 255, r.getrandbits(8), r.getrandbits(8), r.getrandbits(8)])
    eb, mb = FORMATS[fmt]
    top = (1 << eb) - 1
    e = r.choice([0, 0, 1, r.randrange(top), r.randrange(top), r.randrange(top), r.randrange(1, 6), top if r.random() < .05 else 2])
    return r.getrandbits(1) << (eb + mb) | e << mb | r.choice([0, 1, (1 << mb) - 1, r.getrandbits(mb), r.getrandbits(mb), r.getrandbits(mb)])


def near(r, a, b, fmt):
    """A c: an fp32 close to minus the largest product, for cancellation, or a random one; for integers any word."""
    if fmt in ('int8', 'uint8'):
        return r.choice([0, 0x7fffffff, 0x80000000, 0xffffffff, r.getrandbits(25), r.getrandbits(32), r.getrandbits(32)])
    vs = [value(x, fmt)[2] * value(y, fmt)[2] for x, y in zip(a, b) if value(x, fmt)[1] == value(y, fmt)[1] == 'num']
    kind = r.randrange(3)
    if kind and any(vs):
        x = round32(-max(vs, key=abs) * F(r.choice([1, 1, 2, 3]), r.choice([1, 2, 1 << 20, 1 << 24, 1 << 26])))
        return (x ^ r.getrandbits(4)) & 0xffffffff if kind == 1 and x & 0x7f800000 != 0x7f800000 else x
    return draw(r, 'fp32')


def chosen(fmt, m):
    """Inputs whose error is large: with every cut in one direction, or with subnormal factors."""
    if fmt == 'fp16':       # 1 + 2^-23 less 1.999 2^-24 and m - 1 times 1.999 2^-25
        return [([0x17ff] + [0x13ff] * (m - 1), [0x8400] * m, 0x3f800001),
                ([1], [1], 0x257fffff), ([1], [1], 0xa57fffff), ([1], [0x3c00], 0x2c7fffff)]
    if fmt == 'fp8':        # 2^16 + 126 2^-10 in one lane, 126 2^-14 in each other one, and 2^-7
        return [([0x78, 0x29] + [0x19, 0] * (m // 2 - 1), [0x78, 0x2e] + [0x1e, 0] * (m // 2 - 1), 0x3bffffff)]
    if fmt == 'bf8':        # 2^16 + 120 2^-12, 120 2^-14 and 2^-7
        return [([0x5c, 0x31] + [0x2d, 0] * (m // 2 - 1), [0x5c, 0x32] + [0x2e, 0] * (m // 2 - 1), 0x3bffffff)]
    return []


def compare(size, latency, rtl, specs):
    r = random.Random(7)
    unit, ok = Netlist(rtl), True
    print(f'unit: {unit.a} and gates, {unit.l} registers')
    for fmt, spec in specs.items():
        w = bits(fmt)
        m = 32 * size // w                              # products
        pack = lambda v: sum(x << w * k for k, x in enumerate(v))
        cases = [(a + [0] * (m - len(a)), b + [0] * (m - len(b)), c) for a, b, c in chosen(fmt, m)]
        few = len(cases)
        while len(cases) < 40000:
            a, b = [draw(r, fmt) for _ in range(m)], [draw(r, fmt) for _ in range(m)]
            if r.random() < .3:
                for k in r.sample(range(m), r.randrange(1, m)):
                    a[k] = 0
            cases.append((a, b, near(r, a, b, fmt)))
        n = len(cases)
        want = [contract(*t, fmt) for t in cases]
        words = {'a': (32 * size, [pack(t[0]) for t in cases]), 'b': (32 * size, [pack(t[1]) for t in cases]), 'c': (32, [t[2] for t in cases])}
        got = {'contract.sv': Netlist(spec).run(words, n),
               'RTL': unit.run({**words, 'fmt': (5, [CODES[fmt]] * n), 'on': (4 * size, [2 ** (4 * size) - 1] * n)}, n, latency)}
        for who, values in got.items():
            bad = [k for k in range(n) if values[k] != want[k]]
            ok &= not bad
            print(f'{fmt}: {who} differs from the exact contract on {len(bad)} of {n} inputs')
            for k in bad[:3]:
                print('  ', [hex(x) for x in cases[k][0] + cases[k][1]], hex(cases[k][2]), 'gives', hex(values[k]), 'not', hex(want[k]))
        if fmt in ('int8', 'uint8'):
            continue
        kinds = [value(x, 'fp32')[1] for x in want]
        print(f'{fmt}: results {kinds.count("num")} finite ({sum(0 < x & 0x7fffffff < 0x800000 for x in want)} subnormal), {kinds.count("inf")} infinite, {kinds.count("nan")} NaN')
        ratios = [x for x in (bounded(*t, d, fmt) for t, d in zip(cases, got['RTL'])) if x is not None]
        bound = 2 * size + 1 if w == 16 else 4 * size + 9
        ok &= max(ratios) <= bound
        print(f'{fmt}: largest error {float(max(ratios)):.4f} times 2^-24 A on the {len(ratios)} inputs without subnormal factors (proved bound {bound})')
        for k, t in enumerate(cases[:few]):
            x, y = value(got['RTL'][k], 'fp32')[2], exact(*t, fmt)
            print(f'RTL: a = {t[0][0]:#x}, b = {t[1][0]:#x}, c = {t[2]:#010x} gives {got["RTL"][k]:#010x}, rounded sum {round32(y):#010x}, relative error {float(abs(x - y) / abs(y)):.4g}, {float(abs(x - y) / size_of(*t, fmt) * 2 ** 24):.4f} times 2^-24 A')
    return ok


def multiplier(path):
    net = Netlist(path)
    width = net.i // 2
    low = min(16, 2 * width)                            # index bits run at once
    full, bad = (1 << (1 << low)) - 1, 0
    period = [sum(((1 << (1 << k)) - 1) << (1 << k) << j for j in range(0, 1 << low, 2 << k)) for k in range(low)]
    index = [net.names[f'{p}[{b}]'][1] for p in 'ab' for b in range(width)]
    for high in range(1 << 2 * width - low):
        inputs = [0] * net.i
        for k, z in enumerate(index):
            inputs[z] = period[k] if k < low else full * (high >> (k - low) & 1)
        out, _ = net.step(inputs, [], full)
        order = [net.names[f'o[{b}]'][1] for b in range(net.o)]
        bad += sum(bin(out[order[2 * b]] ^ out[order[2 * b + 1]]).count('1') for b in range(net.o // 2))
    print(f'mul: {bad} wrong bits over all 2^{2 * width} pairs of {width}-bit operands')
    return bad == 0


if __name__ == '__main__':
    if sys.argv[1] == 'mul':
        good = all([multiplier(path) for path in sys.argv[2:]])
    else:
        good = compare(int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], dict(x.split('=', 1) for x in sys.argv[4:]))
    print('EVALUATE', 'ok' if good else 'FAILED')
    sys.exit(0 if good else 1)
