#!/usr/bin/env python3
"""Складає задачі Go Game Guru (CC BY-NC-SA 4.0) у збірки для папки Go/problems:
перекладає коментарі, літери з діаграм замінює на координати, додає мету задачі.
Запуск: tools/make_ggg.py шлях/до/go-problems dist/Go/problems"""
import json, pathlib, re, sys
here = pathlib.Path(__file__).parent
sys.path.insert(0, str(here))
from sgftree import parse, dump, point, leaves
src, out = pathlib.Path(sys.argv[1]) / 'weekly-go-problems', pathlib.Path(sys.argv[2])
UK = dict(l.rstrip('\n').split('\t') for l in (here / 'ggg_uk.tsv').open(encoding='utf8') if not l.startswith('# '))
GOALS = json.loads((here / 'ggg_goals.json').read_text())
LETTER = re.compile(r'(?<![A-Za-z0-9])([A-H])(?![A-Za-z0-9-])')
lost = []

def translate(en, labels, name):
    t = UK[re.sub(r'\s+', ' ', en.replace('https://gogameguru.com/', '')).strip()]
    head = {'+': 'Правильно. ', '=': 'Теж правильно. '}.get(t[0], '')
    t = head + t.lstrip('+=')
    if t.endswith('~') or '~' in t: t = t.replace('~', ' Чорні можуть краще.')
    for m in LETTER.findall(t):                        # автор забув поставити літеру: таке речення пропускаємо
        if m not in labels:
            lost.append((name, m, en[:70]))
            t = ' '.join(x for x in re.split(r'(?<=[.!?…]) ', t) if m not in LETTER.findall(x))
    def coord(m): return labels[m.group(1)]
    return re.sub(r'  +', ' ', LETTER.sub(coord, t)).strip()

def is_right(t): return bool(re.search(r'(?<!in)(?<!almost )(?<!not )correct', t, re.I))

def walk(n, labels, goal, name, root=False):
    f, kids = n
    own = {v[3:]: point(v) for v in f.get('LB', [])}
    labels = {**labels, **own}
    c = ' '.join(f.pop('C', [])).strip()
    right = not root and is_right(c)
    t = translate(c, labels, name) if c else f.get('UK', [''])[0]
    if root and not t: t = 'Ходять чорні. Знайдіть найкращий хід'
    side, at = goal[:2] if goal else (None, None)
    if root and t == 'Ходять чорні. Знайдіть найкращий хід' and goal:
        t = f'Ходять чорні. Захопіть білу групу {at}' if side == 'w' else f'Ходять чорні. Врятуйте чорну групу {at}'
    if right and t == 'Правильно.' and goal and not kids:
        t += f' Біла група {at} загинула.' if side == 'w' else f' Чорна група {at} жива.'
    for k in list(f):                                  # лишаємо тільки те, що потрібно грі
        if k not in ('SZ', 'AB', 'AW', 'AE', 'B', 'W', 'PL'): del f[k]
    if t: f['C'] = [t.replace('\\', '\\\\').replace(']', '\\]')]
    if right: f['TE'] = ['1']
    for k in kids: walk(k, labels, goal, name)

for i, (d, title) in enumerate([('easy', 'легкі'), ('intermediate', 'середні'), ('hard', 'складні')], 1):
    files = sorted((src / d).glob('*.sgf'), key=lambda f: int(re.search(r'(\d+)\.sgf$', f.name).group(1)))
    games = []
    for f in files:
        root = parse(f.read_text('utf8'))[0]
        goal = GOALS.get(f.name)
        ends = list(leaves(root))
        for leaf, st in (goal[2] if goal else {}).items():
            ends[int(leaf)][-1][0]['UK'] = [f'Біла група {goal[1]} жива.' if goal[0] == 'w' else f'Чорну групу {goal[1]} захоплено.' if st == 'gone' else f'Чорній групі {goal[1]} вже не допомогти.']
        walk(root, {}, GOALS.get(f.name), f.name, True)
        games.append('(' + dump(root) + ')')
    text = '\n'.join(games) + '\n'
    (out / f'ggg-{i}-{d}.sgf').write_text(text.replace('(;', f'(;XT[Go Game Guru: {title} ({len(files)})]', 1), 'utf8')
print('літер без координат:', len(lost)); print(*lost, sep='\n')
