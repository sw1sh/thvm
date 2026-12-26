#!/usr/bin/env python3
# Flatten quoted includes for the embedded runtime source. Expand each
# local file once, keeping system headers and unresolved includes for
# the compiler. This lets the installed paclet compile programs without
# the original source checkout.
#
# Usage:
#   python3 tools/build/inline_includes.py src/aot/module.c > build/aot_module.c

import sys
import os
import re

INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"')


def expand(path, seen, out):
    canon = os.path.realpath(path)
    if canon in seen:
        out.append('// (already inlined: {})\n'.format(path))
        return
    seen.add(canon)
    here = os.path.dirname(path)
    out.append('// === inlined: {} ===\n'.format(path))
    with open(path, 'r') as f:
        for line in f:
            m = INCLUDE_RE.match(line)
            if m:
                inc = m.group(1)
                resolved = os.path.normpath(os.path.join(here, inc))
                if os.path.exists(resolved):
                    expand(resolved, seen, out)
                    continue
                # Fall through (let clang error if the include is broken).
            out.append(line)
    out.append('// === end: {} ===\n'.format(path))


def main():
    if len(sys.argv) != 2:
        sys.stderr.write('usage: inline_includes.py <root.c>\n')
        sys.exit(1)
    out = []
    expand(sys.argv[1], set(), out)
    sys.stdout.write(''.join(out))


if __name__ == '__main__':
    main()
