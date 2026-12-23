// node build_story.js історія.ink результат.json: те саме, що «Export to JSON» у редакторі Inky. Потрібен npm-пакет inkjs.
const { Compiler } = require('inkjs/full'), fs = require('fs'), [, , i, o] = process.argv;
fs.writeFileSync(o, new Compiler(fs.readFileSync(i, 'utf8').replace(/^\uFEFF/, ''), { errorHandler: (m, t) => { if (t > 0) { console.error(m); if (t > 1) process.exit(1); } } }).Compile().ToJson());
