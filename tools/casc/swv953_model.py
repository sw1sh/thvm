"""Check a particular interpretation of SWV953-1 over the natural numbers.

Each clause is universally quantified. Ask Z3 for a counterexample to
one clause at a time in quantifier-free linear integer arithmetic.
"""
from pathlib import Path
import re
import subprocess
import sys


CONSTANTS = {
    "c_Type_Oty_OVoid": 0, "c_Type_Oty_OBoolean": 1, "c_Type_Oty_OInteger": 2,
    "c_Type_Oty_ONT": 3, "v_T____": 1,
}
TRUE_PREDICATES = {"c_Decl_Ois__class": 3, "c_Decl_Ois__type": 3, "c_WellTypeRT_OWTrt": 5}

# (arity, argument to which the partial inverse of Class applies).
INVERSES = {
    "v_sko__TypeRel__Xwiden__Xcases__3": (1, 0),
    "v_sko__TypeRel__Xwiden__Xcases__1": (3, 1),
    "v_sko__TypeRel__Xwiden__Xcases__2": (3, 2),
    "c_TypeRel_Osko__TypeRel__XClass__widen__1__1": (1, 0),
    "c_TypeRel_Osko__TypeRel__Xwiden__Class__1__1": (4, 2),
    "c_Type_Osko__Type__XrefTE__1__1": (1, 0),
    "c_Type_Osko__Type__Xis__refT__def__1__1": (1, 0),
    "c_Type_Osko__Type__Xty__Xnchotomy__1__1": (1, 0),
    "c_Type_Osko__Type__Xty__Xexhaust__1__1": (1, 0),
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def interpretation(symbol, args, offset):
    """Return a Boolean or an integer term. Unconstrained functions denote zero."""
    if symbol in TRUE_PREDICATES:
        require(len(args) == TRUE_PREDICATES[symbol], symbol)
        return True, "true"
    if symbol == "c_TypeRel_Owiden":
        require(len(args) == 4, symbol)
        x, y = args[1:3]
        return True, f"(or (= {x} {y}) (and (= {x} 3) (>= {y} 4)))"
    if symbol == "c_Type_Ois__refT":
        require(len(args) == 1, symbol)
        return True, f"(>= {args[0]} 3)"
    if symbol in INVERSES:
        arity, index = INVERSES[symbol]
        require(len(args) == arity, symbol)
        value = args[index]
        return False, f"(ite (>= {value} 4) (- {value} 4) 0)"
    if symbol == "c_Type_Oty_OClass":
        require(len(args) == 1, symbol)
        return False, f"(+ {args[0]} {offset})"
    require(symbol not in CONSTANTS or not args, symbol)
    return False, str(CONSTANTS.get(symbol, 0))


def translate(source, offset):
    code = re.sub(r"%[^\n]*", "", source)
    tokens = re.findall(r"!=|[(),.~|=]|[a-zA-Z][a-zA-Z_0-9]*", code)
    require("".join(tokens) == "".join(code.split()), "unsupported input syntax")
    signature = {}
    i = 0

    def take(expected=None):
        nonlocal i
        require(i < len(tokens), "truncated clause")
        token = tokens[i]
        i += 1
        require(expected is None or token == expected, f"expected {expected}, found {token}")
        return token

    def accept(token):
        if i < len(tokens) and tokens[i] == token:
            take()
            return True
        return False

    def term():
        name = take()
        require(re.fullmatch(r"[a-zA-Z][a-zA-Z0-9_]*", name), "expected a term")
        if name[0].isupper():
            variables.add(name)
            return False, name
        args = []
        if accept("("):
            while True:
                predicate, arg = term()
                require(not predicate, name)
                args.append(arg)
                if not accept(","):
                    break
            take(")")
        require(signature.setdefault(name, len(args)) == len(args), name)
        return interpretation(name, args, offset)

    def literal():
        negated = accept("~")
        predicate, value = term()
        if not predicate:
            op = take()
            require(op in ("=", "!="), "missing equality or unknown predicate")
            predicate, right = term()
            require(not predicate, "equality involving a predicate")
            value = f"(= {value} {right})"
            negated ^= op == "!="
        return f"(not {value})" if negated else value

    clauses = []
    commands = ["(set-logic QF_LIA)"]
    while i < len(tokens):
        take("cnf")
        take("(")
        name = take()
        take(",")
        require(take() in ("axiom", "negated_conjecture"), name)
        take(",")
        variables = set()
        grouped = accept("(")
        terms = [literal()]
        while accept("|"):
            terms.append(literal())
        if grouped:
            take(")")
        take(")")
        take(".")
        clauses.append(name)
        commands.extend([f"; {name}", "(push 1)"])
        for variable in sorted(variables):
            commands.extend([f"(declare-const {variable} Int)", f"(assert (>= {variable} 0))"])
        commands.extend(["(assert (not (or " + " ".join(terms) + ")))", "(check-sat)", "(pop 1)"])
    require(len(clauses) == len(set(clauses)) == 45, "expected 45 distinct clauses")
    return clauses, "\n".join(commands) + "\n"


def violations(source, offset, out=None):
    names, query = translate(source, offset)
    if out is not None:
        out.write_text(query)
    result = subprocess.run(["z3", "-T:4", "-in"], input=query, text=True, capture_output=True,
                            check=True, timeout=8)
    statuses = result.stdout.split()
    require(len(statuses) == len(names) and set(statuses) <= {"sat", "unsat"}, "incomplete Z3 result")
    return [name for name, status in zip(names, statuses) if status == "sat"]


def verify(source, out):
    require(not violations(source, 4, out), "the interpretation fails an original clause")
    bad = violations(source, 0)
    require(bad, "changing the class constructor had no effect")
    goal = "v_T____ != c_Type_Oty_OVoid"
    require(source.count(goal) == 1, "missing conjecture")
    changed = source.replace(goal, goal.replace("!=", "="))
    require(violations(changed, 4) == ["cls_conjecture_0"], "unexpected changed conjecture result")
    print(f"SWV953-1 checked all 45 clauses. Changed constructor violates {len(bad)}. Changed goal fails.")


if __name__ == "__main__":
    verify(Path(sys.argv[1]).read_text(encoding="ascii"), Path(sys.argv[2]))
