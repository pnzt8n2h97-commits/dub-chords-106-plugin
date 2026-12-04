// Removes the developer notes (HTML, CSS and JS comments) from UI/index.html for shipped builds, so nobody unpacking the app
// can read them. No dependencies. Every script is syntax-checked by Node before and after; any doubt = fail, ship nothing.
// node tools/strip_notes.mjs <in.html|in.js> <out>   (in and out may be the same file)
import fs from 'node:fs';
import vm from 'node:vm';

// JS: remove // and /* */ outside strings, templates and regex literals. Newlines are kept (automatic semicolons stay the same).
export function stripJs(src) {
  let out = '', i = 0, prev = '';             // prev: last significant char/word, decides whether "/" starts a regex
  const n = src.length, braces = [];          // braces: template-literal nesting (true = this "{" opened a ${ })
  const regexAfter = c => c === '' || /[(,=:[!&|?{};+\-*%<>~^]/.test(c) || /^(return|typeof|instanceof|in|of|new|delete|void|throw|case|do|else|yield|await)$/.test(c);
  const keepNl = s => (s.includes('\n') ? '\n'.repeat(s.split('\n').length - 1) : ' ');
  const tmpl = () => {                        // inside `...`; returns at the closing ` or at ${
    while (i < n) {
      const c = src[i];
      if (c === '\\') { out += src.slice(i, i + 2); i += 2; continue; }
      if (c === '`') { out += c; i++; return 'end'; }
      if (c === '$' && src[i + 1] === '{') { out += '${'; i += 2; braces.push(true); return 'expr'; }
      out += c; i++;
    }
    throw new Error('unterminated template');
  };
  while (i < n) {
    const c = src[i], d = src[i + 1];
    if (c === '/' && d === '/') { while (i < n && src[i] !== '\n') i++; continue; }
    if (c === '/' && d === '*') { const e = src.indexOf('*/', i + 2); if (e < 0) throw new Error('unterminated comment'); out += keepNl(src.slice(i, e + 2)); i = e + 2; continue; }
    if (c === '"' || c === "'") {
      let j = i + 1; while (j < n && src[j] !== c) { if (src[j] === '\\') j++; if (src[j] === '\n') throw new Error('newline in string'); j++; }
      out += src.slice(i, j + 1); i = j + 1; prev = 'str'; continue;
    }
    if (c === '`') { out += c; i++; if (tmpl() === 'end') prev = 'str'; else prev = '{'; continue; }
    if (c === '}' && braces.length) {
      const t = braces.pop();
      if (t) { out += c; i++; if (tmpl() === 'end') prev = 'str'; else prev = '{'; continue; }
    }
    if (c === '{') braces.push(false);
    if (c === '/' && regexAfter(prev)) {     // regex literal: copy to the closing / (classes [...] may hold a /)
      let j = i + 1, cls = false;
      while (j < n) { const r = src[j]; if (r === '\\') { j += 2; continue; } if (r === '\n') throw new Error('newline in regex'); if (r === '[') cls = true; else if (r === ']') cls = false; else if (r === '/' && !cls) break; j++; }
      j++; while (/[a-z]/i.test(src[j] || '')) j++;
      out += src.slice(i, j); i = j; prev = 'str'; continue;
    }
    if (/[A-Za-z_$0-9]/.test(c)) { let j = i; while (j < n && /[A-Za-z_$0-9]/.test(src[j])) j++; prev = src.slice(i, j); out += prev; i = j; continue; }
    if (!/\s/.test(c)) prev = c;
    out += c; i++;
  }
  if (braces.length) throw new Error('unbalanced braces');
  return out;
}

// CSS: /* */ outside strings
export function stripCss(src) {
  return src.replace(/("(?:[^"\\\n]|\\.)*"|'(?:[^'\\\n]|\\.)*')|\/\*[\s\S]*?\*\//g, (m, s) => s || '');
}

export function stripHtml(html) {
  const parts = html.split(/(<script\b[^>]*>[\s\S]*?<\/script>|<style\b[^>]*>[\s\S]*?<\/style>)/i);
  return parts.map(p => {
    let m;
    if ((m = /^(<script\b[^>]*>)([\s\S]*?)(<\/script>)$/i.exec(p))) {
      if (/\bsrc=/.test(m[1])) return p;
      const before = m[2], after = stripJs(before);
      new vm.Script(before); new vm.Script(after);      // both must parse, or we stop
      if (stripJs(after) !== after) throw new Error('second pass changed a script');
      return m[1] + after + m[3];
    }
    if ((m = /^(<style\b[^>]*>)([\s\S]*?)(<\/style>)$/i.exec(p))) return m[1] + stripCss(m[2]) + m[3];
    return p.replace(/<!--[\s\S]*?-->/g, '');
  }).join('');
}

if (process.argv[1] && import.meta.url.endsWith(process.argv[1].split(/[\\/]/).pop())) {      // Windows paths use backslashes
  const [, , inp, outp] = process.argv;
  const src = fs.readFileSync(inp, 'utf8');
  let out;
  if (/\.js$/.test(inp)) { out = stripJs(src); new vm.Script(src); new vm.Script(out); if (stripJs(out) !== out) throw new Error('second pass changed ' + inp); }
  else out = stripHtml(src);
  // self-check on known tricky cases
  const t = stripJs("a=b/2/c; r=/\\/\\*x[/]/g; s='//no'; u=`x${'/*'}y${ {a:1}.a }`; // gone\n/* gone */ z=1");
  if (t !== "a=b/2/c; r=/\\/\\*x[/]/g; s='//no'; u=`x${'/*'}y${ {a:1}.a }`; \n  z=1") throw new Error('self-check failed: ' + JSON.stringify(t));
  fs.writeFileSync(outp, out);
  console.log(`notes removed: ${src.length} -> ${out.length} bytes`);
}
