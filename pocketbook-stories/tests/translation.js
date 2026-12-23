// Обидві мови мають проходитися однаково, а зшиті абзаци перекладу бути охайними.
const { Compiler, Story } = require('inkjs/full'), fs = require('fs'), D = __dirname + '/../story/';
const load = f => new Compiler(fs.readFileSync(D + f, 'utf8').replace(/^\uFEFF/, '')).Compile().ToJson();
const E = load('the-intercept.ink'), U = load('the-intercept-uk.ink'), paras = new Map(), ends = {}, taken = new Set(); let bad = 0, r = +(process.env.SEED || 7);
const rnd = n => (r = (r * 1103515245 + 12345) % 2147483648, Math.floor(r / 2147483648 * n));
const vars = s => JSON.stringify(s.variablesState.toJson ? 0 : [...s.variablesState._globalVariables].map(([k, v]) => [k, v.value]));
const seen = {};
for (let k = 0; k < (+process.argv[2] || 600); k++) {
  const e = new Story(E), u = new Story(U); let last = '', log = [];
  for (;;) {
    const a = e.ContinueMaximally(), t = u.ContinueMaximally(); if (t.trim()) last = t;
    for (const p of t.split('\n')) if (p.trim() && !paras.has(p)) paras.set(p, a.trim());
    if (e.currentChoices.length !== u.currentChoices.length || vars(e) !== vars(u)) { bad++; console.log('РІЗНА ЛОГІКА', log.join(' > ')); break; }
    if (!u.currentChoices.length) { const x = e.state.previousPathString || last.trim().split('\n').pop().slice(0, 60); ends[x] = (ends[x] || 0) + 1; break; }
    // найрідше обраний варіант, щоб обійти всю історію
    const c = u.currentChoices.map((x, i) => [seen[x.targetPath.toString()] || 0, rnd(1000), i]).sort((x, y) => x[0] - y[0] || x[1] - y[1])[rnd(4) ? 0 : rnd(u.currentChoices.length)][2];
    const id = u.currentChoices[c].targetPath.toString(); seen[id] = (seen[id] || 0) + 1;
    if (!u.currentChoices[c].text.trim()) { bad++; console.log('ПОРОЖНІЙ ВАРІАНТ', id); }
    log.push(u.currentChoices[c].text); e.ChooseChoiceIndex(c); u.ChooseChoiceIndex(c);
  }
}
const plain = p => p.replace(/<\/?i>/g, '');
for (const p of paras.keys()) {
  const t = plain(p), why = []; let d = 0;
  for (const c of t) { if ('«„'.includes(c)) d++; if ('»“'.includes(c)) d--; if (d < 0) break; }
  if (d || /«[^»]*«/.test(t)) why.push('лапки'); if (/\s[,.!?;:»]|[,;:][^\s\d»—.]|\.\.(?!\.)|«\s|  |[.!?…]»?[А-ЯІЇЄҐ]/.test(t.replace(/!\.\.|\.\.\./g, '…'))) why.push('пунктуація');
  if (/^[а-яіїєґ,.]/.test(t)) why.push('мала літера'); if (!/[.!?…»:]$/.test(t)) why.push('кінець'); if (/[A-Za-z]/.test(t.replace(/h2/g, ''))) why.push('латиниця');
  if (/[ыэъё]/i.test(t)) why.push('літери'); if ((p.match(/<i>/g) || []).length != (p.match(/<\/i>/g) || []).length) why.push('курсив');
  if (why.length) { bad++; console.log(why.join(', ') + ': ' + p); }
}
const j = JSON.parse(U); let all = 0; (function w(x) { if (Array.isArray(x)) x.forEach(w); else if (x && typeof x == 'object') { if (x['*']) all++; Object.values(x).forEach(w); } })(j.root);
console.log(`абзаців: ${paras.size}, обрано різних варіантів: ${Object.keys(seen).length} з ${all}, кінцівок: ${Object.keys(ends).length}`, Object.values(ends).join('/'), 'зауважень:', bad);
if (process.env.SEEN) fs.writeFileSync(process.env.SEEN, Object.keys(seen).join('\n'));
if (process.env.OUT) fs.writeFileSync(process.env.OUT, [...paras.keys()].join('\n'));
process.exit(bad ? 1 : 0);
