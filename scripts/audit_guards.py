"""Label each failed guard in a private copy, retaining short-circuit order."""
import json
import re
import sys
from pathlib import Path


def clauses(expr):
    level = start = 0
    for i, ch in enumerate(expr):
        if ch in '([':
            level += 1
        elif ch in ')]':
            level -= 1
        elif not level and expr.startswith('||', i):
            yield expr[start:i].strip()
            start = i + 2
    yield expr[start:].strip()


def guard(match):
    condition = match[1]
    if condition.count('(') != condition.count(')') or '/*' in condition:
        return match[0]
    statements = []
    for expr in clauses(condition):
        label = json.dumps(' '.join(expr.split()))
        statements.append(f'if ({expr}) return nr_reject({label});')
    return '{ ' + ' '.join(statements) + ' }'


src, dst = map(Path, sys.argv[1:])
dst.parent.mkdir(exist_ok=True)
source = src.read_text(encoding="utf8")
# Restrict rewriting to simple guard returns. Block exits retain their site.
source = re.sub(r'\bif\s*\(([^;{}]+?)\)\s*return false;', guard, source)
lines = source.splitlines()
for i, line in enumerate(lines):
    tag = f'{src.stem}:generated:{i+1}'
    if 'return false;' not in line:
        continue
    context = '\n'.join(lines[max(0,i-12):i+1])
    if 'state.elapsed >=' in context and 'state.invalid' in context:
        lines[i] = line.replace('return false;', 'return nr_reject(state.invalid ? "invalid path access" : !next ? "no successor" : "path reaches event");')
        continue
    if 'trace_grid' in source and 'fallback:' in context:
        lines[i] = line.replace('return false;', 'return nr_reject(!q.valid ? "invalid grid access" : !fits_before_event(p, q.cost + (q.result ? (normal ? 560 : 260) : 120)) ? "grid deadline" : "nested normal declined");')
        continue
    if 'p->cpu = before;' in line or 'p->cpu = saved;' in line:
        test = re.search(r'if \((.*?)\) \{', line)
        if test:
            tag = test[1]
    elif 'if (first != (remaining' in context:
        tag = 'cold poll exceeds room'
    elif '*cycles = 0;' in context and 'p->oc_count = phase;' in context:
        tag = 'rollback at event boundary'
    elif 'if (*cycles > p->next_event - p->cycles) {' in context:
        tag = 'cost exceeds event window'
    lines[i] = line.replace('return false;', f'return nr_reject("{tag}");')
dst.write_text('\n'.join(lines) + '\n', encoding="utf8")
