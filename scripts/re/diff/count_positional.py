"""Count positional location steps in X4 <diff> patches: the selectors another mod's insertion can shift.

usage: python -I count_positional.py <path>...
  a path is a patch file, a folder (searched for *.xml whose root is <diff>), or an extension's .cat (its .dat beside
  it; every .xml entry with a <diff> root). Prints totals per top folder (md, aiscripts, libraries, ...).

The rule matches x4::count_positional_steps (core/src/xml_diff.cpp): a top-level predicate starting with a digit
(`set_value[3]`) is positional; on a `following-sibling::`/`preceding-sibling::` step it is counted as relative
(counted from a neighbour, not from the start of the list); predicates inside string literals or nested ones are not.
"""
import os
import sys
import xml.etree.ElementTree as ET
from collections import defaultdict


def count(xpath):
    pos = rel = 0
    quote = None
    depth = 0
    step = 0
    for i, c in enumerate(xpath):
        if quote:
            if c == quote:
                quote = None
            continue
        if c in "'\"":
            quote = c
        elif c == '[':
            if depth == 0 and i + 1 < len(xpath) and xpath[i + 1].isdigit():
                s = xpath[step:i]
                if s.startswith('following-sibling::') or s.startswith('preceding-sibling::'):
                    rel += 1
                else:
                    pos += 1
            depth += 1
        elif c == ']':
            depth -= 1
        elif c == '/' and depth == 0:
            step = i + 1
    return pos, rel


def patches_in(path):
    """yields (virtual path, bytes) of candidate patch files"""
    if path.lower().endswith('.cat'):
        off = 0
        entries = []
        for line in open(path, encoding='utf-8', errors='replace'):
            line = line.rstrip('\r\n')
            if not line:
                continue
            p = line.rsplit(' ', 3)
            entries.append((p[0], off, int(p[1])))
            off += int(p[1])
        with open(path[:-4] + '.dat', 'rb') as f:
            for name, o, size in entries:
                if name.lower().endswith('.xml'):
                    f.seek(o)
                    yield name, f.read(size)
    elif os.path.isdir(path):
        for root, _, files in os.walk(path):
            for fn in files:
                if fn.lower().endswith('.xml'):
                    full = os.path.join(root, fn)
                    with open(full, 'rb') as f:
                        yield os.path.relpath(full, path).replace('\\', '/'), f.read()
    else:
        with open(path, 'rb') as f:
            yield os.path.basename(path), f.read()


def main(args):
    if not args:
        print(__doc__)
        return 2
    stats = defaultdict(lambda: [0, 0, 0, 0, 0])  # files, ops, positional ops, positional steps, relative steps
    for arg in args:
        for name, data in patches_in(arg):
            if b'<diff' not in data[:4096]:
                continue
            try:
                root = ET.fromstring(data)
            except ET.ParseError as e:
                print(f'{arg}:{name}: {e}', file=sys.stderr)
                continue
            if root.tag != 'diff':
                continue
            st = stats[name.split('/')[0] if '/' in name else '.']
            st[0] += 1
            for op in root:
                if not isinstance(op.tag, str):
                    continue
                st[1] += 1
                pos, rel = count(op.get('sel', ''))
                st[2] += pos > 0
                st[3] += pos
                st[4] += rel
    total = [0] * 5
    print(f'{"folder":<14}{"files":>7}{"ops":>8}{"pos.ops":>9}{"pos.steps":>11}{"relative":>10}')
    for k in sorted(stats):
        v = stats[k]
        total = [a + b for a, b in zip(total, v)]
        print(f'{k:<14}{v[0]:>7}{v[1]:>8}{v[2]:>9}{v[3]:>11}{v[4]:>10}')
    print(f'{"total":<14}{total[0]:>7}{total[1]:>8}{total[2]:>9}{total[3]:>11}{total[4]:>10}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
