"""Lower a local, immutable PC/word map to C99. No trace order or game data inputs."""
import argparse
from pathlib import Path
from collections import defaultdict


def lower(pc, word):
    op, fn = word >> 26, word & 63
    s, t, d, shift = [(word >> n) & 31 for n in (21, 16, 11, 6)]
    a, b = f'r[{s}]', f'r[{t}]'
    imm = word & 65535
    signed = (imm ^ 32768) - 32768
    k = f'{signed & 0xffffffff}u'
    address = f'{a}+{k}'

    def write(dest, value):
        return f'aot_write(c,{dest},{value});'

    def branch(cond, link=False):
        return (f'c->branch=true; if({cond}) c->next_pc=c->pc+{(signed*4)&0xffffffff}u; '
                + (write(31, 'c->pc+4') if link else 'aot_finish(c);'))

    if op == 0:
        if not word:
            return 'aot_finish(c);'
        expr = {0: f'{b}<<{shift}', 2: f'{b}>>{shift}', 3: f'(s32){b}>>{shift}',
                4: f'{b}<<({a}&31)', 6: f'{b}>>({a}&31)', 7: f'(s32){b}>>({a}&31)',
                33: f'{a}+{b}', 35: f'{a}-{b}', 36: f'{a}&{b}', 37: f'{a}|{b}',
                38: f'{a}^{b}', 39: f'~({a}|{b})', 42: f'(s32){a}<(s32){b}', 43: f'{a}<{b}'}
        if fn in (42, 43) and s == t:
            return write(d, '0')
        if fn in expr:
            return write(d, expr[fn])
        if fn in (8, 9):
            return f'c->branch=true; c->next_pc={a}; ' + (write(d, 'c->pc+4') if fn == 9 else 'aot_finish(c);')
        if fn == 12:
            return 'aot_finish(c); cpu_exception(p,EXC_SYS);'
        if fn in (16, 18):
            return 'aot_wait(p); ' + write(d, 'c->hi' if fn == 16 else 'c->lo')
        if fn in (24, 25, 26, 27):
            name = ['mul', 'mulu', 'div', 'divu'][fn-24]
            return f'aot_{name}(p,{a},{b});'
        if fn in (32, 34):
            return f'aot_checked(p,{d},{a},{b},{int(fn == 34)});'
    if op == 1:
        return branch(f'(s32){a}' + ('>=0' if t & 1 else '<0'), t in (16, 17))
    if op in (2, 3):
        return (f'c->branch=true; c->next_pc=(c->pc&0xf0000000u)|{(word&0x3ffffff)*4}u; '
                + (write(31, 'c->pc+4') if op == 3 else 'aot_finish(c);'))
    if op in (4, 5) and s == t:
        return branch('1' if op == 4 else '0')
    if op in (4, 5, 6, 7):
        return branch([f'{a}=={b}', f'{a}!={b}', f'(s32){a}<=0', f'(s32){a}>0'][op-4])
    if op == 8:
        return f'aot_checked(p,{t},{a},{k},0);'
    if 9 <= op <= 15:
        return write(t, [address, f'(s32){a}<{signed}', f'{a}<{k}' if imm else '0',
                         f'{a}&{imm}u', f'{a}|{imm}u', f'{a}^{imm}u', f'{imm<<16}u'][op-9])
    if op == 16:
        if s == 0:
            return f'aot_cop_read(p,{t},{d});'
        if s == 4:
            return f'aot_cop_write(p,{d},{b});'
        if s == 16 and fn == 16:
            return 'aot_rfe(p);'
    if op == 18:
        if s & 16:
            return f'if(aot_gte(p)){{ p->cycles+=(u64)gte_command(&p->gte,{word&0x1ffffff}u); aot_finish(c); }}'
        if s in (0, 2, 4, 6):
            field = 'ctrl' if s & 2 else 'data'
            if s & 4:
                return f'if(aot_gte(p)){{ gte_write_{field}(&p->gte,{d},{b}); aot_finish(c); }}'
            return f'if(aot_gte(p)) aot_load(c,{t},gte_read_{field}(&p->gte,{d}));'
    if op == 27 and pc < 65536:
        return f'aot_finish(c); hle_trap(p,{word&0x3ffffff}u);'
    loads = {32:'lb', 33:'lh', 34:'lwl', 35:'lw', 36:'lbu', 37:'lhu', 38:'lwr', 50:'lwc2', 58:'swc2'}
    stores = {40:'sb', 41:'sh', 42:'swl', 43:'sw', 46:'swr'}
    if op in loads:
        return f'aot_{loads[op]}(p,{address},{t});'
    if op in stores:
        return f'aot_{stores[op]}(p,{address},{b});'
    raise ValueError(f'unsupported operation at {pc:08x}')


def generate(source, out):
    pages = defaultdict(dict)
    for line in source.read_text(encoding='ascii').splitlines():
        pc, word = (int(x, 16) for x in line.split())
        if pc % 4 or not 0 <= pc < 2097152 or not 0 <= word < 2**32:
            raise ValueError('invalid local map')
        if pages[pc >> 10].setdefault(pc, word) != word:
            raise ValueError(f'mutable code at {pc:08x}')
    if not pages:
        raise ValueError('empty map')
    out.mkdir(exist_ok=True, parents=True)
    header = '#include "psx/aot.h"\n'
    dispatch = [header]
    cases = []
    group = []
    for index, (page, sites) in enumerate(sorted(pages.items())):
        sig = f'void page_{page}(psx *p, u64 until)'
        dispatch.append(sig + ';')
        cases.append(f'case {page}: page_{page}(p,until); return;')
        group += [sig + ' {', 'psx_cpu *c=&p->cpu; u32 *r=c->r; (void)r; (void)until;',
                  'switch(c->pc & 0x1fffffu){']
        prev = None
        for pc, word in sorted(sites.items()):
            if prev is not None:
                if pc == prev + 4:
                    group += [f'if(!aot_next(p,until,{pc})) return;', '/* fall through */']
                else:
                    group.append('return;')
            group += [f'case {pc}: if(!aot_begin(p,{word}u)) return;', lower(pc, word)]
            prev = pc
        group += ['return;', 'default: aot_missing(p);', '}}']
        if index % 8 == 7 or index + 1 == len(pages):
            (out / f'block_{index//8}.c').write_text(header + '\n'.join(group), encoding='ascii')
            group.clear()
    dispatch += ['void aot_dispatch(psx *p,u64 until){switch((p->cpu.pc&0x1fffffu)>>10){',
                 *cases, 'default: aot_missing(p); }}']
    (out / 'dispatch.c').write_text('\n'.join(dispatch), encoding='ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    generate(args.source, args.output)
