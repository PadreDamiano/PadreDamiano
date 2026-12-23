// Порівнює src/ink.c з офіційним inkjs: node fuzz.js <ink_cli> <проходжень> файл.ink ...
const { Compiler } = require('inkjs/full'), { Story } = require('inkjs/full'), fs = require('fs'), path = require('path'), cp = require('child_process'), os = require('os');
const [cli, runs, ...files] = process.argv.slice(2); let bad = 0, ok = 0, skipped = 0, N = +runs;
const short = t => t.replace(/(\d\.\d{6})\d+/g, m => (+m).toFixed(5)).replace(/\n+/g, '\n');   // inkjs рахує в double, офіційний рушій у float
let r = +(process.env.SEED || 12345); const rnd = n => (r = (r * 1103515245 + 12345) % 2147483648, Math.floor(r / 2147483648 * n));
for (const f of files) {
  let json, src = fs.readFileSync(f, 'utf8').replace(/^\uFEFF/, '');
  try {
    if (f.endsWith('.json')) json = src;
    else { const c = new Compiler(src, { sourceFilename: null, pluginNames: [], countAllVisits: false, errorHandler: () => { },
      fileHandler: { ResolveInkFilename: x => path.join(path.dirname(f), x), LoadInkFileContents: x => fs.readFileSync(x, 'utf8') } }); json = c.Compile().ToJson(); }
  } catch (e) { skipped++; continue; }
  let input = '', want = [];
  for (let k = 0; k < N; k++) {
    let line = '' + (k + 1), out = `=== ${k + 1}\n`, err = false;
    try {
      const s = new Story(json); s.state.storySeed = k + 1; s.onError = () => { err = true; };
      for (let t = 0; t < 400; t++) {
        let text = ''; while (s.canContinue && !err) text += s.Continue();
        if (err) break;
        out += text; for (const c of s.currentChoices) out += `* ${c.text}\n`;
        if (!s.currentChoices.length || t == 399) break;
        const c = rnd(s.currentChoices.length); line += ' ' + c; out += `> ${c}\n`; s.ChooseChoiceIndex(c);
      }
    } catch (e) { err = true; }
    if (err) continue;
    input += line + '\n'; want.push(out);
  }
  if (!want.length) { skipped++; continue; }
  const tmp = path.join(os.tmpdir(), 'ink-' + process.pid + '.json'); fs.writeFileSync(tmp, json);
  const p = cp.spawnSync(cli, [tmp], { input, maxBuffer: 1 << 30, encoding: 'utf8' }); fs.unlinkSync(tmp);
  if (p.status == 3 && /LIST|зовнішню/.test(p.stdout)) { skipped++; continue; }
  const got = p.stdout.split(/--- кінцівка .*\n/).slice(0, -1); let e = p.status || p.stderr ? `код ${p.status} ${p.stderr}${p.stdout.slice(0, 200)}` : '';
  for (let i = 0; i < want.length && !e; i++) if (short(want[i]) !== short(got[i] || '')) {
    const a = short(want[i]).split('\n'), b = short(got[i] || '').split('\n'); let k = 0; while (a[k] === b[k]) k++;
    e = `рядок ${k}\n--- треба\n${a.slice(Math.max(0, k - 4), k + 3).join('\n')}\n--- вийшло\n${b.slice(Math.max(0, k - 4), k + 3).join('\n')}`; }
  if (e) { bad++; console.log('РІЗНИЦЯ', f, '\n' + e.slice(0, 1800)); } else ok++;
}
console.log(`збіглося файлів: ${ok}, відмінностей: ${bad}, пропущено: ${skipped}`); process.exit(bad ? 1 : 0);
