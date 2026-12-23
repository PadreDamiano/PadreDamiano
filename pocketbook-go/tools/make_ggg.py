#!/usr/bin/env python3
"""Складає задачі Go Game Guru (CC BY-NC-SA 4.0) у збірки для папки Go/problems.
Запуск: tools/make_ggg.py шлях/до/go-problems dist/Go/problems"""
import pathlib, re, sys
src, out = pathlib.Path(sys.argv[1]) / 'weekly-go-problems', pathlib.Path(sys.argv[2])
for i, (d, t) in enumerate([('easy', 'легкі'), ('intermediate', 'середні'), ('hard', 'складні')], 1):
    files = sorted((src / d).glob('*.sgf'), key=lambda f: int(re.search(r'(\d+)\.sgf$', f.name).group(1)))
    text = '\n'.join(f.read_text('utf8').strip() for f in files) + '\n'
    (out / f'ggg-{i}-{d}.sgf').write_text(text.replace('(;', f'(;XT[Go Game Guru: {t} ({len(files)})]', 1), 'utf8')
