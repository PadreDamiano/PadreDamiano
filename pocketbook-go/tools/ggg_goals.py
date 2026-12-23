#!/usr/bin/env python3
"""Визначає мету кожної задачі Go Game Guru рушієм GNU Go і пише tools/ggg_goals.json.
Запуск: tools/ggg_goals.py шлях/до/go-problems build/host/Go.app"""
import json, multiprocessing, pathlib, re, subprocess, sys
sys.path.insert(0, str(pathlib.Path(__file__).parent))
from sgftree import parse, point, leaves
KO = re.compile(r'\bko\b|seki|almost|also possible|possible, but|not bad', re.I)

class Engine:
    def __init__(s): s.p = subprocess.Popen([sys.argv[2], '--engine'], stdin=-1, stdout=-1, stderr=subprocess.DEVNULL, text=True); s('level 8')
    def __call__(s, c):
        s.p.stdin.write(c + '\n'); s.p.stdin.flush(); r = ''
        while (l := s.p.stdout.readline()) != '\n':
            if not l: raise EOFError(c)
            r += l
        return r[0] == '=', r[1:].strip()

def right(n): t = ' '.join(n[0].get('C', [])); return bool(re.search(r'(?<!in)(?<!almost )(?<!not )correct', t, re.I))

def solve(job):
    key, text = job
    root = parse(text)[0]
    g = Engine()
    def setup(path):
        g('boardsize 19'); g('clear_board')
        for k, c in (('AB', 'b'), ('AW', 'w')):
            for v in root[0].get(k, []): g(f'play {c} {point(v)}')
        for n in path[1:]:
            for k, c in (('B', 'b'), ('W', 'w')):
                if k in n[0] and n[0][k][0]: g(f'play {c} {point(n[0][k][0])}')
    setup((root,))
    seen, dragons = set(), []
    for k, c in (('AB', 'b'), ('AW', 'w')):
        for v in root[0].get(k, []):
            p = point(v)
            if p in seen: continue
            stones = g(f'dragon_stones {p}')[1].split() or [p]
            seen.update(stones)
            if len(stones) > 1: dragons.append((c, p, len(stones), g(f'dragon_status {p}')[1].split(' ')[0]))
    res = []
    paths = list(leaves(root))
    good = [p for p in paths if any(right(n) for n in p)]
    bad = [p for p in paths if p not in good and not any(KO.search(' '.join(n[0].get('C', []))) for n in p[1:])]
    good = [p for p in good if not any(KO.search(' '.join(n[0].get('C', []))) for n in p[1:])]
    for kind, ps in (('g', good[:12]), ('b', bad[:12])):
        for path in ps:
            setup(path)
            st = []
            for c, p, *_ in dragons:
                col = g(f'color {p}')[1]
                st.append('gone' if col != {'b': 'black', 'w': 'white'}[c] else g(f'dragon_status {p}')[1].split(' ')[0])
            res.append((kind, st))
    G = [s for k, s in res if k == 'g']; B = [s for k, s in res if k == 'b']
    best = None
    for i, (c, p, size, st0) in enumerate(dragons):
        win = {'gone', 'dead'} if c == 'w' else {'alive'}
        lose = {'alive'} if c == 'w' else {'gone', 'dead', 'critical'}
        if len(G) < 1 or len(B) < 2: continue
        a = sum(s[i] in win for s in G) / len(G); b = sum(s[i] in lose for s in B) / len(B)
        if a == 1 and b >= .75 and st0 not in win and (best is None or size > best[2]): best = (c, p, size)
    # чим закінчуються хибні гілки, які автор лишив без коментаря
    ends = {}
    if best:
        c, p, _ = best
        for i, path in enumerate(paths):
            if any(right(n) for n in path) or path[-1][0].get('C') or 'W' not in path[-1][0]: continue
            setup(path)
            col = g(f'color {p}')[1]
            st = 'gone' if col != {'b': 'black', 'w': 'white'}[c] else g(f'dragon_status {p}')[1].split(' ')[0]
            if c == 'w' and st == 'alive' or c == 'b' and st in ('dead', 'gone'): ends[i] = st
    g.p.kill()
    return key, best, ends

if __name__ == '__main__':
    jobs = []
    for d in ('easy', 'intermediate', 'hard'):
        fs = sorted((pathlib.Path(sys.argv[1]) / 'weekly-go-problems' / d).glob('*.sgf'), key=lambda f: int(re.search(r'(\d+)\.sgf$', f.name).group(1)))
        jobs += [(f.name, f.read_text('utf8')) for f in fs]
    out = {}
    with multiprocessing.Pool(4) as p:
        for key, best, ends in p.imap_unordered(solve, jobs):
            out[key] = best and [best[0], best[1], ends]
    print(len(out), 'задач; мета відома:', sum(v is not None for v in out.values()), '; підсумків гілок:', sum(len(v[2]) for v in out.values() if v))
    pathlib.Path(__file__).with_name('ggg_goals.json').write_text(json.dumps(dict(sorted(out.items())), indent=0) + '\n')
