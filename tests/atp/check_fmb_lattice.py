"""Check each original LAT101-1 or LAT122-1 clause against the emitted finite tables."""
import ast
import hashlib
from itertools import product
from pathlib import Path
import re
import sys

INPUTS = {
    '0a6883b99fa1df899d09f8b842c71e2d191d3b427c8b7352b98ca1b1f5de8ce9': 'LAT101-1',
    '8f34c97449390aa3f39e78908d000980590613a74443f4bb293c2b039ace6f25': 'LAT122-1',
}


def require(cond, msg):
    if not cond:
        raise ValueError(msg)


raw = Path(sys.argv[1]).read_bytes()
problem = INPUTS[hashlib.sha256(raw).hexdigest()]
clauses = re.findall(r'cnf\((\w+),(?:axiom|negated_conjecture),\s*([^.]*)\)\.', raw.decode())
require(len(clauses) == 10, 'expected ten lattice clauses')
output = Path(sys.argv[2]).read_text()
require(output.count('SZS output start FiniteModel') == output.count('SZS output end FiniteModel') == 1,
        'expected one model')
out = output.split('SZS output start FiniteModel')[1].split('SZS output end FiniteModel')[0]
E = r"'fmb_\$i_([1-9][0-9]*)'"
domain = re.findall(r"tff\('declare_\$i[0-9]+',type," + E + r":\$i\)\.", out)
n = len(domain)
require(1 <= n <= 24 and domain == [str(i + 1) for i in range(n)], 'domain must be 1..n with n <= 24')
elements = re.search(r"tff\('finite_domain_\$i',axiom,(.*?)\)\s*\)\.", out, re.S)
require(elements and re.findall(r'X\s*=\s*' + E, elements.group(1)) == domain,
        'domain closure does not list the elements')
distinct = re.findall(E + r'\s*!=\s*' + E, out)
require(set(distinct) == {(x, y) for i, x in enumerate(domain) for y in domain[i + 1:]},
        'missing distinct elements')
constants = {}
for name in 'abc':
    values = re.findall(',axiom,' + name + ' = ' + E + r'\)\.', out)
    require(len(values) == 1 and values[0] in domain, 'missing or malformed ' + name)
    constants[name] = values[0]

tables = {}
for name in ('meet', 'join'):
    rows = re.findall(r'(?m)^\s*&?\s*' + name + r'\(' + E + ',' + E + r'\) = ' + E + r'\s*$', out)
    table = {(x, y): z for x, y, z in rows}
    require(len(rows) == len(table) and table.keys() == set(product(domain, repeat=2))
            and set(table.values()) <= set(domain), 'incomplete or duplicated ' + name)
    tables[name] = table


def value(term, env):
    if isinstance(term, ast.Name):
        return env[term.id]
    require(isinstance(term, ast.Call) and isinstance(term.func, ast.Name) and
            len(term.args) == 2 and not term.keywords, 'unexpected lattice term')
    return tables[term.func.id][value(term.args[0], env), value(term.args[1], env)]


checks = 0
for name, eq in clauses:
    lhs, op, rhs = re.split(r'(!?=)', eq)
    terms = [ast.parse(t.strip(), mode='eval').body for t in (lhs, rhs)]
    variables = sorted(set(re.findall(r'[XYZ]', eq)))
    for row in product(domain, repeat=len(variables)):
        env = dict(constants, **dict(zip(variables, row)))
        valid = value(terms[0], env) == value(terms[1], env)
        if valid != (op == '='):
            raise ValueError(f'violated {name} at {env}')
        checks += 1
print(f'{problem} verified |D|={n} constants={constants} clauses={len(clauses)} assignments={checks}')
