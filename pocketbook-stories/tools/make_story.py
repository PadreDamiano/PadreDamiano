#!/usr/bin/env python3
"""Підставляє переклад у файл ink: логіка береться з оригіналу, текст із таблиці.
make_story.py оригінал.ink переклад.uk.txt результат.ink
У таблиці «номер рядка|текст» (без позначок *, -, (мітка), {умова} і кінцевих <> та ->) або «=Напис|переклад» для кнопок;
«@рядок» додається на початок файлу."""
import re, sys
src, table, out = sys.argv[1:4]
lines = open(src, encoding='utf-8-sig').read().split('\n')
labels, tr, head = {}, {}, []
for l in open(table, encoding='utf-8'):
    l = l.rstrip('\n')
    if not l or l.startswith('#'): continue
    if l[0] == '@': head.append(l[1:]); continue
    k, v = l.split('|', 1)
    if k[0] == '=': labels[k[1:]] = v
    else:
        assert int(k) not in tr, k
        tr[int(k)] = v
PRE = re.compile(r'^(\s*(?:[-*](?!>)\s*)*(?:\(\w+\)\s*)?)')
COND = re.compile(r'^(?:\{[^:{}|]*\}\s*)+')
SUF = re.compile(r'((?:\s*<>)?\s*(?:->\s*[\w.]*)?\s*)$')
used, missing, comment = set(), [], False
for i, l in enumerate(lines):
    s = l.strip()
    if '/*' in s: comment = True
    if comment:
        if '*/' in s: comment = False
        continue
    if not s or s.startswith(('//', '~', 'VAR ', 'CONST ', '=')): continue
    pre = PRE.match(l).group(1); rest = l[len(pre):]
    if '*' in pre:
        c = COND.match(rest)
        if c: pre += c.group(0); rest = rest[c.end():]
    suf = SUF.search(rest).group(1); mid = rest[:len(rest) - len(suf)]
    n = i + 1
    if n in tr:
        lines[i] = pre + tr[n] + suf; used.add(n)
    elif re.fullmatch(r'\[[^\]]*\]', mid):
        if mid[1:-1] in labels: lines[i] = pre + '[' + labels[mid[1:-1]] + ']' + suf
        else: missing.append((n, mid))
    elif re.search(r'[A-Za-z]{2}', re.sub(r'\{[^:|}]*:|\{[^}]*\}|//.*|->\s*[\w.]*|\belse:', '', mid)) : missing.append((n, l))
for m in missing: print('НЕ ПЕРЕКЛАДЕНО', *m)
for n in sorted(set(tr) - used): print('ЗАЙВИЙ РЯДОК', n)
open(out, 'w', encoding='utf-8').write('\n'.join(head + lines))
sys.exit(bool(missing or set(tr) - used))
