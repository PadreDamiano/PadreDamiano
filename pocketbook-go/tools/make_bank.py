#!/usr/bin/env python3
"""Перетворює problems.lua з ko-toolbox/tsumego.koplugin (GPL-3.0) на src/bank.c.
Запуск: tools/make_bank.py шлях/до/problems.lua > src/bank.c"""
import re, sys

src = re.sub(r'--[^\n]*', '', open(sys.argv[1], encoding='utf8').read())
tok = re.findall(r'"[^"]*"|[A-Za-z_]\w*|-?\d+|[{}=,\[\]]', src[src.index('return') + 6:])
i = 0

def value():
    global i
    t = tok[i]; i += 1
    if t == '{':
        d, n = {}, 1
        while tok[i] != '}':
            if tok[i] == '[':
                key = tok[i + 1].strip('"'); i += 4
                d[key] = value()
            elif tok[i + 1] == '=':
                key = tok[i]; i += 2
                d[key] = value()
            else:
                d[n] = value(); n += 1
            if tok[i] == ',': i += 1
        i += 1
        return d
    return t[1:-1] if t[0] == '"' else int(t)

def node(n):
    out = []
    for m in sorted(n['w'], key=lambda m: (m != n['m'], m)):
        w = n['w'][m]
        out.append(f'(;B[{m}]C[Correct])' if w == 1 else f'(;B[{m}];W[{w.get("r", "")}]{node(w["n"])})')
    for m in sorted(n.get('l', {})):
        r = n['l'][m]
        out.append(f'(;B[{m}]' + (f';W[{r}]' if r else '') + ')')
    return ''.join(out)

levels = {1: [], 2: [], 3: []}
for p in value().values():
    wall = 'X' if p['kind'] == 'kill' else 'O'
    st = {'X': [], 'O': []}
    for r, row in enumerate(p['rows'].values()):
        for c, ch in enumerate(row):
            ch = wall if ch == '#' else ch
            if ch in st: st[ch].append(f'[{chr(97 + c)}{chr(97 + r)}]')
    task = 'Чорні починають і вбивають білих' if p['kind'] == 'kill' else 'Чорні починають і рятують свою групу'
    levels[min(3, p['level'])].append(
        f'(;SZ[19]AB{"".join(st["X"])}AW{"".join(st["O"])}C[{task}]{node(p["tree"])})')

print('/* Згенеровано tools/make_bank.py. Задачі: ko-toolbox/tsumego.koplugin, GPL-3.0. Не редагувати. */')
print('#include "problems.h"')
for l in levels:
    print(f'static const char level{l}[] =')
    for s in levels[l]: print(f'"{s}"')
    print(';')
print('const char *const bank[BANK_LEVELS] = { level1, level2, level3 };')
print('const char *const bank_names[BANK_LEVELS] = { "Легкі: 1 хід", "Середні: 2 ходи", "Складні: 3 ходи й більше" };')
print({l: len(v) for l, v in levels.items()}, file=sys.stderr)
