// A sandbox terminal: C++ supplies the theme, the page runs an in-memory shell.
#include <cstdio>
#include <format>
#include <print>
#include <string>
#include <shadcn/core.hpp>

using namespace shadcn;

std::string css(Rgba colour) {
    const auto byte = [](double channel) { return static_cast<int>(channel * 255.0 + 0.5); };
    return std::format("rgba({},{},{},{:.3f})", byte(colour.r), byte(colour.g), byte(colour.b), colour.a);
}

constexpr const char* kPage = R"HTML(
* { box-sizing: border-box; }
html, body { height: 100%; margin: 0; }
body { background: var(--bg); color: var(--fg); padding: 16px; display: flex;
       font: 14px/1.55 ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; }
main { flex: 1; min-width: 0; display: flex; flex-direction: column; overflow: hidden;
       background: var(--card); border: 1px solid var(--border); border-radius: 12px; }
main:focus-within { border-color: var(--accent); }
header { display: flex; align-items: center; gap: 8px; padding: 10px 14px;
         border-bottom: 1px solid var(--border); color: var(--muted); font-size: 12px; }
header span { flex: 1; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
button { font: inherit; color: var(--fg); background: transparent; cursor: pointer;
         border: 1px solid var(--border); border-radius: 6px; padding: 3px 10px; }
button:hover, button:focus-visible { border-color: var(--accent); outline: none; }
#screen { flex: 1; min-height: 0; overflow-y: auto; padding: 14px; cursor: text; }
#log > div { white-space: pre-wrap; overflow-wrap: anywhere; }
.muted { color: var(--muted); }
.error { color: #f87171; }
.prompt { color: var(--accent); white-space: pre; }
#line { display: flex; }
input { flex: 1; min-width: 0; padding: 0; border: 0; outline: 0; background: transparent;
        color: inherit; font: inherit; caret-color: var(--accent); }
</style>
</head>
<body>
<main>
  <header><span id="title"></span>
    <button id="clear" type="button">Clear</button>
    <button id="reset" type="button">Reset</button></header>
  <div id="screen">
    <div id="log" role="log" aria-live="polite"></div>
    <div id="line"><label class="prompt" id="prompt" for="input"></label>
      <input id="input" aria-label="Command" autocomplete="off" autocapitalize="off"
             autocorrect="off" spellcheck="false" enterkeyhint="go" autofocus></div>
  </div>
</main>
<script>
(() => {
'use strict';
const $ = id => document.getElementById(id);
const log = $('log'), input = $('input'), screenEl = $('screen');
const HOME = ['home', 'guest'];
const dir = entries => ({ kids: new Map(Object.entries(entries || {})) });
const file = text => ({ text });
const fail = message => { throw new Error(message); };
let root, cwd, previous, history = [], cursor = 0, draft = '';

function seed() {
  root = dir({
    home: dir({ guest: dir({
      'readme.txt': file('Welcome to the sandbox.\nEverything here lives in memory.\nReload or run reset to start over.\n'),
      'fruit.txt': file('pear\napple\nfig\nbanana\ncherry\n'),
      projects: dir({ 'hello.cpp': file('#include <print>\n\nint main() {\n    std::println("Hello, sandbox!");\n}\n') })
    }) }),
    etc: dir({ motd: file('Be curious. Nothing here can break.\n') }),
    tmp: dir()
  });
  cwd = [...HOME]; previous = [...HOME];
}

// Paths
function resolve(path) {
  let base = [...cwd];
  if (path === '~' || path.startsWith('~/')) { base = [...HOME]; path = path.slice(2); }
  else if (path.startsWith('/')) base = [];
  for (const part of path.split('/')) {
    if (part === '..') base.pop();
    else if (part && part !== '.') base.push(part);
  }
  return base;
}
const lookup = parts => parts.reduce((node, part) => node && node.kids ? node.kids.get(part) : undefined, root);
const show = parts => '/' + parts.join('/');
const within = (parts, parent) => parent.every((part, i) => parts[i] === part);
function pretty(parts) {
  return within(parts, HOME) ? ['~', ...parts.slice(HOME.length)].join('/') : show(parts);
}
const find = path => lookup(resolve(path)) || fail(path + ': no such file or directory');
function read(path) {
  const node = find(path);
  return node.kids ? fail(path + ': is a directory') : node.text;
}
function parentOf(path) {
  const parts = resolve(path), name = parts.pop();
  if (!name) fail(path + ': invalid target');
  const parent = lookup(parts);
  if (!parent || !parent.kids) fail(path + ': parent directory does not exist');
  return { parent, name };
}
function write(path, text, append) {
  const { parent, name } = parentOf(path), old = parent.kids.get(name);
  if (old && old.kids) fail(path + ': is a directory');
  parent.kids.set(name, file((append && old ? old.text : '') + text));
}
const clone = node => node.kids
  ? { kids: new Map([...node.kids].map(([name, kid]) => [name, clone(kid)])) } : file(node.text);
const names = node => [...node.kids.keys()].sort();
const label = (node, name) => name + (node.kids.get(name).kids ? '/' : '');

// Text helpers
const lines = text => text === '' ? [] : text.replace(/\n$/, '').split('\n');
const join = list => list.length ? list.join('\n') + '\n' : '';
const source = (paths, stdin) => paths.length ? paths.map(read).join('') : stdin;
const need = (args, count, usage) => { if (args.length < count) fail('usage: ' + usage); };
function slice(args, stdin, last) {
  let count = 10;
  args = [...args];
  if (args[0] === '-n') { count = Number(args[1]); args.splice(0, 2); }
  else if (/^-\d+$/.test(args[0] || '')) count = Number(args.shift().slice(1));
  if (!Number.isInteger(count) || count < 0) fail('invalid line count');
  const all = lines(source(args, stdin));
  return join(last ? all.slice(Math.max(0, all.length - count)) : all.slice(0, count));
}
function calculate(text) {
  let at = 0;
  const peek = () => { while (text[at] === ' ') at++; return text[at]; };
  const atom = () => {
    const c = peek();
    if (c === '-') { at++; return -atom(); }
    if (c === '(') {
      at++; const value = sum();
      if (peek() !== ')') fail('missing )');
      at++; return value;
    }
    const match = /^(\d+\.?\d*|\.\d+)/.exec(text.slice(at));
    if (!match) fail('invalid expression');
    at += match[0].length; return Number(match[0]);
  };
  const product = () => {
    let value = atom();
    while (peek() && '*/%'.includes(peek())) {
      const op = text[at++], right = atom();
      if (op !== '*' && right === 0) fail('division by zero');
      value = op === '*' ? value * right : op === '/' ? value / right : value % right;
    }
    return value;
  };
  const sum = () => {
    let value = product();
    while (peek() && '+-'.includes(peek())) value = text[at++] === '+' ? value + product() : value - product();
    return value;
  };
  const value = sum();
  if (peek()) fail('unexpected ' + peek());
  return Number(value.toPrecision(12));
}
function transfer(args, move) {
  need(args, 2, (move ? 'mv' : 'cp') + ' <source> <target>');
  const [from, to] = args.filter(arg => arg !== '-r');
  if (!from || !to) fail('expected a source and a target');
  const node = find(from), origin = resolve(from);
  let target = resolve(to);
  const existing = lookup(target);
  if (existing && existing.kids) target.push(origin[origin.length - 1] || fail('cannot use /'));
  if (show(target) === show(origin)) fail('source and target are the same');
  if (node.kids && within(target, origin)) fail('cannot place a directory inside itself');
  if (node.kids && !move && !args.includes('-r')) fail(from + ': is a directory (use cp -r)');
  if (move && within(cwd, origin)) fail('cannot move the current directory');
  const { parent, name } = parentOf(show(target)), old = parent.kids.get(name);
  if (old && (old.kids || node.kids)) fail(to + ': target already exists');
  parent.kids.set(name, clone(node));
  if (move) { const spot = parentOf(show(origin)); spot.parent.kids.delete(spot.name); }
  return '';
}

const commands = {
  help: ['list commands', () => join(Object.keys(commands).sort().map(name => name.padEnd(10) + commands[name][0]))
    + '\nCombine with | > >> && ;   Keys: Tab, Up/Down, Ctrl+L, Ctrl+C\n'],
  ls: ['list a directory (-l for sizes)', args => {
    const long = args.includes('-l'), path = args.find(arg => !arg.startsWith('-')) || '.', node = find(path);
    if (!node.kids) return path + '\n';
    return join(names(node).map(name => {
      const kid = node.kids.get(name);
      return (long ? String(kid.kids ? kid.kids.size : kid.text.length).padStart(7) + (kid.kids ? ' items  ' : ' chars  ') : '')
        + label(node, name);
    }));
  }],
  cd: ['change directory (cd - goes back)', args => {
    const next = args[0] === '-' ? previous : resolve(args[0] || '~'), node = lookup(next);
    if (!node) fail(args[0] + ': no such directory');
    if (!node.kids) fail(args[0] + ': not a directory');
    previous = cwd; cwd = next; return '';
  }],
  pwd: ['print the current directory', () => show(cwd) + '\n'],
  cat: ['print files', (args, stdin) => source(args, stdin)],
  echo: ['print text', args => args.join(' ') + '\n'],
  touch: ['create empty files', args => {
    need(args, 1, 'touch <file>...');
    args.forEach(path => { if (!lookup(resolve(path))) write(path, ''); }); return '';
  }],
  mkdir: ['create directories (-p for parents)', args => {
    const deep = args.includes('-p'), paths = args.filter(arg => arg !== '-p');
    need(paths, 1, 'mkdir [-p] <directory>...');
    for (const path of paths) {
      const parts = resolve(path);
      for (let i = deep ? 1 : parts.length; i <= parts.length; i++) {
        const part = show(parts.slice(0, i)), node = lookup(parts.slice(0, i));
        if (node) { if (!deep || !node.kids) fail(path + ': already exists'); continue; }
        const spot = parentOf(part); spot.parent.kids.set(spot.name, dir());
      }
    }
    return '';
  }],
  rm: ['remove files (-r for directories)', args => {
    const deep = args.some(arg => /^-r?f?r?$/.test(arg) && arg.includes('r')), paths = args.filter(arg => !arg.startsWith('-'));
    need(paths, 1, 'rm [-r] <path>...');
    for (const path of paths) {
      const node = find(path);
      if (node.kids && !deep) fail(path + ': is a directory (use rm -r)');
      if (within(cwd, resolve(path))) fail(path + ': contains the current directory');
      const spot = parentOf(path); spot.parent.kids.delete(spot.name);
    }
    return '';
  }],
  cp: ['copy (-r for directories)', args => transfer(args, false)],
  mv: ['move or rename', args => transfer(args, true)],
  tree: ['show a directory tree', args => {
    const out = [args[0] || '.'], node = find(out[0]);
    const walk = (current, indent) => names(current).forEach((name, i, all) => {
      const last = i === all.length - 1, kid = current.kids.get(name);
      out.push(indent + (last ? '└── ' : '├── ') + label(current, name));
      if (kid.kids) walk(kid, indent + (last ? '    ' : '│   '));
    });
    if (node.kids) walk(node, '');
    return join(out);
  }],
  grep: ['find lines with text (-i ignores case)', (args, stdin) => {
    const loose = args[0] === '-i', rest = loose ? args.slice(1) : args;
    need(rest, 1, 'grep [-i] <text> [file]...');
    const fold = text => loose ? text.toLowerCase() : text;
    return join(lines(source(rest.slice(1), stdin)).filter(line => fold(line).includes(fold(rest[0]))));
  }],
  head: ['first lines (-n count)', (args, stdin) => slice(args, stdin, false)],
  tail: ['last lines (-n count)', (args, stdin) => slice(args, stdin, true)],
  sort: ['sort lines (-r reverses)', (args, stdin) => {
    const sorted = lines(source(args.filter(arg => arg !== '-r'), stdin)).sort();
    return join(args.includes('-r') ? sorted.reverse() : sorted);
  }],
  wc: ['count lines, words, characters', (args, stdin) => {
    const text = source(args, stdin);
    return [lines(text).length, (text.match(/\S+/g) || []).length, text.length].join('  ') + '\n';
  }],
  calc: ['evaluate arithmetic, e.g. calc (2+3)*4', args => { need(args, 1, 'calc <expression>'); return calculate(args.join(' ')) + '\n'; }],
  date: ['show the date and time', () => new Date().toString() + '\n'],
  whoami: ['show the user', () => 'guest\n'],
  history: ['show previous commands', () => join(history.map((line, i) => String(i + 1).padStart(4) + '  ' + line))],
  clear: ['clear the screen', () => { log.replaceChildren(); return ''; }],
  reset: ['restore the original files', () => { seed(); log.replaceChildren(); greet(); return ''; }]
};

// Shell
function tokenize(line) {
  const out = [];
  let word = null, quote = '';
  const flush = () => { if (word !== null) out.push({ word }); word = null; };
  for (let i = 0; i < line.length; i++) {
    const c = line[i];
    if (quote) {
      if (c === quote) quote = '';
      else if (c === '\\' && quote === '"' && '"\\'.includes(line[i + 1] || ' ')) word += line[++i];
      else word += c;
    } else if (c === '"' || c === "'") { quote = c; word = word || ''; }
    else if (c === '\\' && i + 1 < line.length) word = (word || '') + line[++i];
    else if (/\s/.test(c)) flush();
    else if (c === '|' || c === ';' || c === '>' || (c === '&' && line[i + 1] === '&')) {
      flush();
      const pair = c === '&' || (c === '>' && line[i + 1] === '>');
      out.push({ op: pair ? c + c : c });
      if (pair) i++;
    } else word = (word || '') + c;
  }
  if (quote) fail('unclosed quote');
  flush();
  return out;
}
function parse(line) {
  const jobs = [];
  let job = { stages: [[]], after: ';' };
  const finish = () => {
    if (job.stages.some(stage => !stage.length)) fail('syntax error: missing command');
    jobs.push(job);
  };
  const tokens = tokenize(line);
  for (let i = 0; i < tokens.length; i++) {
    const { op, word } = tokens[i];
    if (!op) job.stages[job.stages.length - 1].push(word);
    else if (op === '|') { if (job.out) fail('syntax error: pipe after redirect'); job.stages.push([]); }
    else if (op[0] === '>') {
      const next = tokens[++i];
      if (!next || next.op) fail('syntax error: missing file after ' + op);
      job.out = { path: next.word, append: op === '>>' };
    } else {
      finish(); job = { stages: [[]], after: op };
      if (op === ';' && i === tokens.length - 1) return jobs;
    }
  }
  finish();
  return jobs;
}
function print(text, kind) {
  if (!text) return;
  const row = document.createElement('div');
  row.textContent = text.replace(/\n$/, '') || ' ';
  if (kind) row.className = kind;
  log.append(row);
  while (log.childElementCount > 1000) log.firstChild.remove();
}
function run(line) {
  let jobs, ok = true;
  try { jobs = parse(line); } catch (error) { print(error.message, 'error'); return; }
  for (const job of jobs) {
    if (job.after === '&&' && !ok) continue;
    let name = 'shell';
    try {
      let text = '';
      for (const [command, ...args] of job.stages) {
        name = command;
        if (!Object.hasOwn(commands, command)) fail('command not found (try help)');
        text = commands[command][1](args, text);
      }
      if (job.out) write(job.out.path, text, job.out.append); else print(text);
      ok = true;
    } catch (error) { print(name + ': ' + error.message, 'error'); ok = false; }
  }
}
function greet() { print('Sandbox terminal. Type help for commands, or try: sort fruit.txt | head -n 3', 'muted'); }
function refresh() {
  $('prompt').textContent = pretty(cwd) + ' $ ';
  $('title').textContent = 'guest@sandbox: ' + pretty(cwd);
  screenEl.scrollTop = screenEl.scrollHeight;
}
function echo(line) {
  const row = document.createElement('div'), mark = document.createElement('span');
  mark.className = 'prompt'; mark.textContent = pretty(cwd) + ' $ ';
  row.append(mark, line); log.append(row);
}
function submit(line) {
  echo(line);
  if (line.trim()) {
    if (history[history.length - 1] !== line) history.push(line);
    run(line);
  }
  cursor = history.length; draft = ''; input.value = '';
  refresh();
}
function complete() {
  const before = input.value.slice(0, input.selectionStart), after = input.value.slice(input.selectionStart);
  const word = /[^\s|;&>]*$/.exec(before)[0], lead = before.slice(0, before.length - word.length);
  let stem = word, options;
  if (/(^|[|;&])\s*$/.test(lead)) options = Object.keys(commands).filter(name => name.startsWith(word)).map(name => name + ' ');
  else {
    const cut = word.lastIndexOf('/') + 1, node = lookup(resolve(word.slice(0, cut) || '.'));
    stem = word.slice(cut);
    options = node && node.kids ? names(node).filter(name => name.startsWith(stem))
      .map(name => node.kids.get(name).kids ? name + '/' : name + ' ') : [];
  }
  if (!options.length) return;
  let common = options[0];
  for (const option of options) while (!option.startsWith(common)) common = common.slice(0, -1);
  if (common.length > stem.length) {
    const escaped = common.slice(stem.length).replace(/ (?=.)/g, '\\ ');
    input.value = before + escaped + after;
    input.selectionStart = input.selectionEnd = before.length + escaped.length;
  } else if (options.length > 1) { echo(input.value); print(options.join('  '), 'muted'); refresh(); }
}
function recall(step) {
  const next = cursor + step;
  if (next < 0 || next > history.length) return;
  if (cursor === history.length) draft = input.value;
  cursor = next;
  input.value = cursor === history.length ? draft : history[cursor];
  input.selectionStart = input.selectionEnd = input.value.length;
}

// Enter is handled here, not by a <form>: sandboxed frames can block form submission.
input.addEventListener('keydown', event => {
  if (event.isComposing) return;
  const key = event.key.toLowerCase();
  if (key === 'enter') { event.preventDefault(); submit(input.value); }
  else if (key === 'tab' && !event.shiftKey && input.value) { event.preventDefault(); complete(); }
  else if (key === 'arrowup') { event.preventDefault(); recall(-1); }
  else if (key === 'arrowdown') { event.preventDefault(); recall(1); }
  else if (event.ctrlKey && key === 'l') { event.preventDefault(); log.replaceChildren(); }
  else if (event.ctrlKey && key === 'c' && input.selectionStart === input.selectionEnd) {
    event.preventDefault(); echo(input.value + '^C'); input.value = ''; cursor = history.length; refresh();
  }
});
screenEl.addEventListener('click', () => { if (!String(getSelection())) input.focus(); });
$('clear').addEventListener('click', () => { log.replaceChildren(); input.focus(); });
$('reset').addEventListener('click', () => { commands.reset[1](); refresh(); input.focus(); });
seed(); greet(); refresh(); input.focus();
})();
</script>
</body>
</html>
)HTML";

int main() {
    const Theme theme = Theme::preset(ThemePreset::Violet, ColorMode::Dark);
    const auto paint = [&](Role role) { return css(theme.color(role)); };

    std::print("<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
               "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
               "<title>Sandbox terminal</title>\n<style>\n");
    std::print(":root {{ color-scheme: dark; --bg: {}; --card: {}; --border: {}; --fg: {}; --muted: {}; --accent: {}; }}",
               paint(Role::Background), paint(Role::Card), paint(Role::Border), paint(Role::CardForeground),
               paint(Role::MutedForeground), paint(Role::Chart1));
    std::fputs(kPage, stdout);
}
