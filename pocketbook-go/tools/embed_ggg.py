#!/usr/bin/env python3
"""Перетворює dist/Go/problems/ggg-*.sgf на файл C для особистої збірки (tools/build.sh arm personal)."""
import pathlib, re, sys
files = sorted(pathlib.Path(sys.argv[1]).glob('ggg-*.sgf'))
assert len(files) == 3
print('/* Go Game Guru, David Ormerod, An Younggil, CC BY-NC-SA 4.0. Лише для особистого користування. */')
texts, names = [f.read_text('utf8') for f in files], [f.name for f in files]
def quoted(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('?', '\\?') + '\\n"'
for i, t in enumerate(texts):
    print(f'static const char g{i}[] =')
    print('\n'.join(quoted(line) for line in t.splitlines()), ';')
print('const char *const ggg[3] = { g0, g1, g2 };')
print('const char *const ggg_files[3] = {', ', '.join(f'"/{n}"' for n in names), '};')
print('const char *const ggg_names[3] = {', ', '.join('"%s"' % re.search(r'XT\[([^\]]*)', t).group(1) for t in texts), '};')
