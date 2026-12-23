"""Маленький розбір SGF зі збереженням порядку полів: вузол = (поля, діти)."""
import re
TOKEN = re.compile(r'([();])|([A-Z]+)\s*((?:\[(?:\\.|[^\]\\])*\]\s*)+)', re.S)
VALUE = re.compile(r'\[((?:\\.|[^\]\\])*)\]', re.S)

def parse(text):
    """Повертає список коренів."""
    roots, stack, cur = [], [], None
    for m in TOKEN.finditer(text):
        if m.group(1) == '(': stack.append(cur)
        elif m.group(1) == ')': cur = stack.pop() if stack else None   # в одному файлі є зайва дужка
        elif m.group(1) == ';':
            n = ({}, [])
            (cur[1] if cur else roots).append(n)
            cur = n
        else: cur[0].setdefault(m.group(2), []).extend(VALUE.findall(m.group(3)))
    return roots

def dump(n):
    s = ''
    while True:
        s += ';' + ''.join(k + ''.join(f'[{v}]' for v in vs) for k, vs in n[0].items())
        if len(n[1]) != 1: break
        n = n[1][0]
    return s + '\n'.join('(' + dump(c) + ')' for c in n[1])

def point(v, size=19): return 'ABCDEFGHJKLMNOPQRST'[ord(v[0]) - 97] + str(size - ord(v[1]) + 97)

def leaves(n, path=()):
    path = path + (n,)
    if not n[1]: yield path
    for c in n[1]: yield from leaves(c, path)
