#!/usr/bin/env node
'use strict';

/* Smoke checks for the cstar VSCode extension.
 *
 * Node-only: no network, no dependencies beyond the repo itself.
 *
 *   node editors/vscode/test/smoke.js     (from the repo root)
 *   node test/smoke.js                    (from editors/vscode)
 *   npm test                              (from editors/vscode, same thing)
 *
 * What it checks:
 *   - the TextMate grammar: repository shape, keyword/operator/literal rules,
 *     and a tiny line tokenizer that exercises the real regexes (so `b"x"`
 *     matching, slice colons, etc. are tested behaviorally, not just by
 *     eyeballing the JSON);
 *   - snippets: every declared snippet has a prefix/body/description and the
 *     expected first body line;
 *   - the completion provider: the module is loaded with a stubbed `vscode`
 *     API, `activate()` is run, and the registered provider is invoked with a
 *     fake document — keywords, builtins, reserved-name suppression and (2B)
 *     method completions after `.` are all checked on real returned items;
 *   - the 0.2.1 surface: `variable.` cross-scope highlighting, qualifier
 *     completions (global/parent/sibling functions, never methods), the
 *     `variable` contextual completion + snippet, and the Run button's
 *     "run the file you are on" resolution (clicked resource → active
 *     editor → save-before-run → closed-terminal recovery);
 *   - package.json + language-configuration.json contributions.
 *
 * Exit code 0 = all green, 1 = at least one failure.
 */

const fs = require('fs');
const path = require('path');
const Module = require('module');

const EXT_ROOT = path.join(__dirname, '..');
const readJson = (p) => JSON.parse(fs.readFileSync(path.join(EXT_ROOT, p), 'utf8'));
const readText = (p) => fs.readFileSync(path.join(EXT_ROOT, p), 'utf8');
const fileExists = (p) => fs.existsSync(path.join(EXT_ROOT, p));

const grammar = readJson('syntaxes/cstar.tmLanguage.json');
const snippets = readJson('snippets/cstar.json');
const pkg = readJson('package.json');
const langCfg = readJson('language-configuration.json');
const extSrc = readText('src/extension.js');
const readme = readText('README.md');

// ---------------------------------------------------------------------------
// Check bookkeeping
// ---------------------------------------------------------------------------

const sections = [];
let total = 0;
let failed = 0;
const failures = [];

function section(name) {
  sections.push({ name, at: total });
}

function check(desc, ok) {
  total += 1;
  if (!ok) {
    failed += 1;
    failures.push(desc);
  }
}

// ---------------------------------------------------------------------------
// Mini TextMate tokenizer (line-oriented, enough for smoke purposes)
//
// Semantics mirror TextMate: at each position the rule with the LOWEST match
// index wins; ties go to the rule that appears FIRST in the pattern list.
// begin/end regions consume the whole region (unterminated regions run to the
// end of the line) and their inner patterns are scanned recursively.
// ---------------------------------------------------------------------------

const reCache = new Map();
function rx(src, extra) {
  const key = src + '|' + (extra || 'g');
  let r = reCache.get(key);
  if (!r) {
    // `d` (hasIndices) gives exact capture-group offsets; `g` for lastIndex.
    r = new RegExp(src, extra ? extra + 'gd' : 'gd');
    reCache.set(key, r);
  }
  return r;
}

function flatten(patterns, depth) {
  const out = [];
  if (depth > 32) return out;
  for (const p of patterns) {
    if (!p) continue;
    if (p.include) {
      if (p.include === '$self' || p.include === '$base') {
        out.push(...flatten(grammar.patterns, depth + 1));
      } else if (p.include[0] === '#') {
        const r = grammar.repository[p.include.slice(1)];
        if (!r) continue;
        if (r.patterns && !r.match && !r.begin) out.push(...flatten(r.patterns, depth + 1));
        else out.push(r);
      }
      continue;
    }
    if (p.match || p.begin) out.push(p);
    else if (p.patterns) out.push(...flatten(p.patterns, depth + 1));
  }
  return out;
}

let ROOT_RULES = null;
function rootRules() {
  if (!ROOT_RULES) ROOT_RULES = flatten(grammar.patterns, 0);
  return ROOT_RULES;
}

function pushTok(out, s, e, scopes, text) {
  if (e <= s) return;
  out.push({ s, e, t: text.slice(s, e), scopes });
}

function emitCaptures(m, captures, baseScopes, text, out) {
  if (!captures || !m.indices) return;
  for (const key of Object.keys(captures)) {
    const cap = captures[key];
    if (!cap || !cap.name) continue;
    const idx = Number(key);
    const span = m.indices[idx];
    if (!span) continue;
    pushTok(out, span[0], span[1], baseScopes.concat([cap.name]), text);
  }
}

function scan(text, rules, from, to, inherited, out, depth) {
  if (depth > 32 || from >= to) return;
  let pos = from;
  let guard = 0;
  while (pos < to && guard++ < 5000) {
    let bestIdx = Infinity;
    let bestRule = null;
    let bestM = null;
    for (const r of rules) {
      const re = rx(r.match || r.begin);
      re.lastIndex = pos;
      const m = re.exec(text);
      if (!m) continue;
      if (m.index >= to) continue;
      if (m.index + m[0].length > to) continue; // would overrun the region
      if (m.index < bestIdx) {
        bestIdx = m.index;
        bestRule = r;
        bestM = m;
      }
    }
    if (!bestRule) break;

    const m = bestM;
    if (bestRule.begin) {
      const bEnd = m.index + m[0].length;
      const er = rx(bestRule.end);
      er.lastIndex = bEnd;
      const em = er.exec(text);
      const closed = !!em && em.index <= to;
      const regionEnd = closed ? em.index + em[0].length : to;
      const innerEnd = closed ? em.index : to;
      const scopes = inherited.concat(bestRule.name ? [bestRule.name] : []);
      if (bestRule.name) pushTok(out, m.index, regionEnd, scopes, text);
      emitCaptures(m, bestRule.beginCaptures, scopes, text, out);
      if (closed) emitCaptures(em, bestRule.endCaptures, scopes, text, out);
      if (bestRule.patterns) {
        scan(text, flatten(bestRule.patterns, 0), bEnd, innerEnd, scopes, out, depth + 1);
      }
      pos = closed && em[0].length === 0 ? bEnd : regionEnd;
    } else {
      const scopes = inherited.concat(bestRule.name ? [bestRule.name] : []);
      if (bestRule.name) pushTok(out, m.index, m.index + m[0].length, scopes, text);
      emitCaptures(m, bestRule.captures, scopes, text, out);
      pos = m[0].length === 0 ? m.index + 1 : m.index + m[0].length;
    }
  }
}

function tokenize(line) {
  const out = [];
  scan(line, rootRules(), 0, line.length, [], out, 0);
  return out;
}

function hasScope(tok, scope) {
  return !!tok && tok.scopes.indexOf(scope) !== -1;
}

// All tokens with exact text.
function tokensWithText(line, str) {
  return tokenize(line).filter((t) => t.t === str);
}

function anyScope(toks, scope) {
  return toks.some((t) => hasScope(t, scope));
}

// Debug aid: `node test/smoke.js --tokens 'b"x"' 'xs[1:2]'` prints the
// tokenizer's tokens + scopes for eyeballing the grammar.
if (process.argv[2] === '--tokens') {
  for (const line of process.argv.slice(3)) {
    process.stdout.write(line + '\n');
    for (const t of tokenize(line)) {
      process.stdout.write(
        `  [${t.s},${t.e}) ${JSON.stringify(t.t)}  ${t.scopes.join(' ')}\n`
      );
    }
  }
  process.exit(0);
}

// ---------------------------------------------------------------------------
// Completion-provider harness: load extension.js with a stubbed `vscode`
// ---------------------------------------------------------------------------

const captured = {
  provider: null,
  selector: null,
  triggers: null,
  hoverProvider: null,
  commands: {},
  terminals: [],
};
// Resolved when the (async) dirty-run scenario finishes; the report waits
// for it when set — see the bottom of this file.
let late = null;

const fakeVscode = {
  window: {
    createOutputChannel: () => ({ appendLine() {} }),
    showWarningMessage() {},
    showInformationMessage() {},
    showErrorMessage() {},
    activeTextEditor: undefined,
    createTerminal: (name) => {
      const t = {
        name,
        shown: 0,
        sent: [],
        show() { t.shown += 1; },
        sendText(text) { t.sent.push(text); },
        dispose() {},
      };
      captured.terminals.push(t);
      return t;
    },
    onDidCloseTerminal: () => ({ dispose() {} }),
  },
  languages: {
    createDiagnosticCollection: () => ({ set() {}, delete() {} }),
    registerCompletionItemProvider: (selector, provider, ...rest) => {
      captured.provider = provider;
      captured.selector = selector;
      captured.triggers = rest;
      return { dispose() {} };
    },
    registerHoverProvider: (selector, provider) => {
      captured.hoverProvider = provider;
      return { dispose() {} };
    },
  },
  commands: {
    registerCommand: (id, fn) => {
      captured.commands[id] = fn;
      return { dispose() {} };
    },
  },
  workspace: {
    textDocuments: [],
    onDidChangeTextDocument: () => ({ dispose() {} }),
    onDidOpenTextDocument: () => ({ dispose() {} }),
    onDidSaveTextDocument: () => ({ dispose() {} }),
    onDidCloseTextDocument: () => ({ dispose() {} }),
    getConfiguration: () => ({ get: (k, d) => d }),
  },
  CompletionItem: class {
    constructor(label, kind) {
      this.label = label;
      this.kind = kind;
    }
  },
  CompletionItemKind: {
    Method: 1, Function: 2, Variable: 5, Keyword: 13,
  },
  MarkdownString: class {
    constructor(value) { this.value = value === undefined ? '' : String(value); }
    appendMarkdown(s) { this.value += String(s); return this; }
    appendCodeblock(code, lang) {
      this.value += '```' + (lang || '') + '\n' + String(code) + '\n```\n';
      return this;
    }
  },
  Hover: class {
    constructor(contents, range) {
      this.contents = contents;
      this.range = range;
    }
  },
  SnippetString: class {
    constructor(value) { this.value = String(value); }
  },
  Range: class {
    constructor(a, b, c, d) {
      if (typeof a === 'object') { this.start = a; this.end = b; }
      else { this.start = { line: a, character: b }; this.end = { line: c, character: d }; }
    }
  },
  DiagnosticSeverity: { Error: 0 },
};

const origLoad = Module._load;
Module._load = function (request, parent, isMain) {
  if (request === 'vscode') return fakeVscode;
  return origLoad.call(this, request, parent, isMain);
};

const ext = require(path.join(EXT_ROOT, 'src', 'extension.js'));
Module._load = origLoad;

ext.activate({ subscriptions: [] });

function makeDoc(text) {
  const lines = text.split('\n');
  const isWord = (c) => !!c && /[A-Za-z0-9_]/.test(c);
  return {
    languageId: 'cstar',
    isClosed: false,
    version: 1,
    lineCount: lines.length,
    // The method-completion branch resolves imported modules relative to
    // the document's folder (document.uri.fsPath) — the fake doc needs one.
    uri: {
      fsPath: path.join(EXT_ROOT, 'smoke-fake.cst'),
      toString: () => 'file://' + path.join(EXT_ROOT, 'smoke-fake.cst'),
    },
    getText: (range) => {
      if (!range) return text;  // no range: the whole document (userDecls)
      const ln = lines[range.start.line] !== undefined ? lines[range.start.line] : '';
      return ln.slice(range.start.character, range.end.character);
    },
    lineAt: (i) => ({ text: lines[i] !== undefined ? lines[i] : '' }),
    getWordRangeAtPosition: (pos) => {
      const line = lines[pos.line] !== undefined ? lines[pos.line] : '';
      let s = pos.character;
      let e = pos.character;
      while (s > 0 && isWord(line[s - 1])) s--;
      while (e < line.length && isWord(line[e])) e++;
      if (s === e) return undefined;
      return { start: { line: pos.line, character: s }, end: { line: pos.line, character: e } };
    },
  };
}

/** Run the registered completion provider; cursor sits at `cursorIndex`. */
function completions(text, cursorIndex) {
  const before = text.slice(0, cursorIndex);
  const line = (before.match(/\n/g) || []).length;
  const character = cursorIndex - (before.lastIndexOf('\n') + 1);
  const position = { line, character };
  return captured.provider.provideCompletionItems
    ? captured.provider.provideCompletionItems(makeDoc(text), position)
    : captured.provider(makeDoc(text), position);
}

/** Run the registered hover provider; cursor sits at `cursorIndex`. */
function hover(text, cursorIndex) {
  const before = text.slice(0, cursorIndex);
  const line = (before.match(/\n/g) || []).length;
  const character = cursorIndex - (before.lastIndexOf('\n') + 1);
  const position = { line, character };
  return captured.hoverProvider
    ? captured.hoverProvider.provideHover(makeDoc(text), position)
    : undefined;
}
const hoverText = (h) => (h && h.contents && h.contents.value) || '';

const labelOf = (item) => (typeof item.label === 'string' ? item.label : item.label.label);
const findItem = (items, label) => items.find((i) => labelOf(i) === label);
const docText = (item) => (item.documentation ? item.documentation.value : '');
const snippetText = (item) => (item.insertText && item.insertText.value ? item.insertText.value : '');

// ===========================================================================
// Sections
// ===========================================================================

// ---------------------------------------------------------------------------
section('grammar structure');

check('grammar has scopeName source.cstar', grammar.scopeName === 'source.cstar');
check('grammar name is cstar', grammar.name === 'cstar');
const ROOT_INCLUDES = [
  'comments', 'strings', 'numbers', 'function-definition', 'main-block',
  'assignment', 'keywords', 'keywords-control', 'keywords-other',
  'constants', 'builtin', 'function-call', 'operators', 'punctuation',
];
const rootIncludeNames = grammar.patterns.map((p) => p.include).filter(Boolean);
for (const inc of ROOT_INCLUDES) {
  check(`root patterns include #${inc}`, rootIncludeNames.indexOf('#' + inc) !== -1);
  check(`repository has #${inc}`, !!grammar.repository[inc]);
}
check('every root include resolves', rootIncludeNames.every((n) => !!grammar.repository[n.slice(1)]));

// ---------------------------------------------------------------------------
section('keywords (M1 + 2A)');

function ruleMatches(name, word) {
  const r = new RegExp(grammar.repository[name].match);
  r.lastIndex = 0;
  return r.test(word);
}

const M1_KEYWORDS = ['main', 'return'];
const A2_KEYWORDS = [
  'if', 'elif', 'else', 'for', 'while', 'break', 'continue',
  'switch', 'case', 'pass', 'and', 'or', 'not', 'in',
];
const CONSTANTS = ['True', 'False', 'None'];

for (const w of M1_KEYWORDS) {
  check(`keywords rule matches ${w}`, ruleMatches('keywords', w));
  check(`${w} tokenizes as keyword.control`, anyScope(tokenize(w), 'keyword.control.cstar'));
}
for (const w of A2_KEYWORDS) {
  const inControl = ruleMatches('keywords-control', w);
  const inOther = ruleMatches('keywords-other', w);
  check(`2A keyword ${w} present in a keyword rule`, inControl || inOther);
  const toks = tokenize(w);
  check(
    `${w} tokenizes as keyword.*`,
    anyScope(toks, 'keyword.control.cstar') || anyScope(toks, 'keyword.other.cstar')
  );
}
for (const w of CONSTANTS) {
  check(`constants rule matches ${w}`, ruleMatches('constants', w));
  check(`${w} tokenizes as constant.language`, anyScope(tokenize(w), 'constant.language.cstar'));
}
check('keywords scope is keyword.control.cstar',
  grammar.repository.keywords.name === 'keyword.control.cstar');
check('keywords-control scope is keyword.control.cstar',
  grammar.repository['keywords-control'].name === 'keyword.control.cstar');
check('keywords-other scope is keyword.other.cstar',
  grammar.repository['keywords-other'].name === 'keyword.other.cstar');
check('word boundary: iffy not a keyword', !ruleMatches('keywords-control', 'iffy'));
check('word boundary: returning not a keyword', !ruleMatches('keywords', 'returning'));

// ---------------------------------------------------------------------------
section('operators (2A surface)');

const OPERATOR_SRC = grammar.repository.operators.match;
check('operators scope is keyword.operator.cstar',
  grammar.repository.operators.name === 'keyword.operator.cstar');
const OPERATORS = [
  '==', '!=', '<=', '>=', '**', '<<', '>>',
  '+=', '-=', '*=', '/=', '%=', '&=', '|=', '^=', '**=', '<<=', '>>=',
  '+', '-', '*', '/', '%', '<', '>', '=', '&', '|', '^', '~',
];
for (const op of OPERATORS) {
  check(`operators rule matches ${op}`, new RegExp('^(?:' + OPERATOR_SRC + ')$').test(op));
}
for (const op of ['+', '-=', '**=']) {
  const toks = tokenize('a ' + op + ' b');
  const opTok = toks.find((t) => t.t === op);
  check(`tokenize: ${op} gets operator scope`, hasScope(opTok, 'keyword.operator.cstar'));
}
check('operators rule does not match -> (retired)', !new RegExp('^(?:' + OPERATOR_SRC + ')$').test('->'));
check('retired-arrow rule exists', !!grammar.repository['retired-arrow']);
check('retired-arrow scope is invalid.illegal',
  grammar.repository['retired-arrow'].name === 'invalid.illegal.retired.cstar');
{
  const toks = tokenize('a -> b');
  const arrow = toks.find((t) => t.t === '->');
  check('tokenize: -> gets invalid.illegal scope',
    !!arrow && hasScope(arrow, 'invalid.illegal.retired.cstar'));
}

// ---------------------------------------------------------------------------
section('literals, comments, calls');

check('numbers rule matches int', ruleMatches('numbers', '42'));
check('numbers rule matches float', ruleMatches('numbers', '3.14'));
check('numbers rule scope', grammar.repository.numbers.name === 'constant.numeric.cstar');
check('builtin rule matches print()', ruleMatches('builtin', 'print()'));
check('builtin rule matches range()', ruleMatches('builtin', 'range()'));
check('builtin rule: bare print not builtin', !ruleMatches('builtin', 'print'));
check('builtin rule: printx(not builtin)', !ruleMatches('builtin', 'printx()'));
check('builtin scope is support.function.cstar',
  grammar.repository.builtin.name === 'support.function.cstar');
check('function-call matches foo()', ruleMatches('function-call', 'foo()'));
check('function-call does not match bare foo', !ruleMatches('function-call', 'foo'));
check('function-call scope is variable.function.cstar',
  grammar.repository['function-call'].name === 'variable.function.cstar');

const fnDef = new RegExp(grammar.repository['function-definition'].match, 'd');
const fnM = fnDef.exec('add(a):');
check('function-definition matches declaration', !!fnM && fnM[2] === 'add');
const fnM2 = fnDef.exec('greet():');
check('function-definition matches parameterless declaration', !!fnM2 && fnM2[2] === 'greet');
check('function-definition rejects bare `greet:` (not a declaration)', !fnDef.exec('greet:'));
check('function-definition rejects a call statement `greet(x)`', !fnDef.exec('greet(x)'));
check('function-definition does not match `else:`', !fnDef.exec('else:'));
check('function-definition does not match `if x:`', !fnDef.exec('if x:'));
check('function-definition name capture scope',
  grammar.repository['function-definition'].captures['2'].name === 'entity.name.function.cstar');

const mainM = new RegExp(grammar.repository['main-block'].match, 'd').exec('main:');
check('main-block matches main:', !!mainM && mainM[2] === 'main');

check('string scope is string.quoted.double.cstar',
  grammar.repository.strings.name === 'string.quoted.double.cstar');
check('string escape rule present',
  (grammar.repository.strings.patterns || []).some((p) => p.name === 'constant.character.escape.cstar'));
const commentNames = grammar.repository.comments.patterns.map((p) => p.name);
check('# line comment scoped', commentNames.indexOf('comment.line.number-sign.cstar') !== -1);
check('// line comment scoped', commentNames.indexOf('comment.line.double-slash.cstar') !== -1);
check('/* */ block comment scoped', commentNames.indexOf('comment.block.cstar') !== -1);

const asg = new RegExp(grammar.repository.assignment.match, 'd');
let am = asg.exec('x = 1');
check('assignment matches `x = 1`', !!am);
check('assignment captures target x', am && am[2] === 'x');
check('assignment target scope is variable.other.readwrite.cstar',
  grammar.repository.assignment.captures['2'].name === 'variable.other.readwrite.cstar');
check('assignment does not match `x == 1`', !asg.test('x == 1'));
const AUGOPS = ['+', '-', '*', '/', '%', '**', '&', '|', '^', '<<', '>>'];
for (const op of AUGOPS) {
  check(`assignment matches \`x ${op}= 1\``, asg.test(`x ${op}= 1`));
}

// ---------------------------------------------------------------------------
section('grammar behavior (tokenizer)');

{
  const t = tokenize('x = 1');
  check('`x = 1`: x is assignment target', hasScope(t.find((k) => k.t === 'x'), 'variable.other.readwrite.cstar'));
  check('`x = 1`: = is operator', hasScope(t.find((k) => k.t === '='), 'keyword.operator.cstar'));
  check('`x = 1`: 1 is number', hasScope(t.find((k) => k.t === '1'), 'constant.numeric.cstar'));
}
{
  const t = tokenize('x += 1');
  check('`x += 1`: target scoped', hasScope(t.find((k) => k.t === 'x'), 'variable.other.readwrite.cstar'));
  check('`x += 1`: += operator scoped', hasScope(t.find((k) => k.t === '+='), 'keyword.operator.cstar'));
}
{
  const t = tokenize('if x > 0:');
  check('`if x > 0:`: if keyword', hasScope(t.find((k) => k.t === 'if'), 'keyword.control.cstar'));
  check('`if x > 0:`: colon punctuation', hasScope(t.find((k) => k.t === ':'), 'punctuation.cstar'));
  check('`if x > 0:`: > operator', hasScope(t.find((k) => k.t === '>'), 'keyword.operator.cstar'));
}
{
  const t = tokenize('add(a):');
  check('declaration: add entity.name.function', hasScope(t.find((k) => k.t === 'add'), 'entity.name.function.cstar'));
  check('declaration: open paren punctuation', hasScope(t.find((k) => k.t === '('), 'punctuation.cstar'));
  check('declaration: colon punctuation', hasScope(t.find((k) => k.t === ':'), 'punctuation.cstar'));
}
{
  const t = tokenize('main:');
  check('main: entity.name.function', hasScope(t.find((k) => k.t === 'main'), 'entity.name.function.cstar'));
}
{
  const t = tokenize('for i in range(3):');
  check('for header: for keyword', hasScope(t.find((k) => k.t === 'for'), 'keyword.control.cstar'));
  check('for header: in keyword', hasScope(t.find((k) => k.t === 'in'), 'keyword.other.cstar'));
  check('for header: call paren punctuation', hasScope(t.find((k) => k.t === '('), 'punctuation.cstar'));
  check('for header: range builtin', hasScope(t.find((k) => k.t === 'range'), 'support.function.cstar'));
  check('for header: colon punctuation', hasScope(t.find((k) => k.t === ':'), 'punctuation.cstar'));
}
{
  const t = tokenize('switch v:');
  check('switch header keyword', hasScope(t.find((k) => k.t === 'switch'), 'keyword.control.cstar'));
  const c = tokenize('case 1:');
  check('case label keyword', hasScope(c.find((k) => k.t === 'case'), 'keyword.control.cstar'));
  check('case label number', hasScope(c.find((k) => k.t === '1'), 'constant.numeric.cstar'));
  check('case colon punctuation', hasScope(c.find((k) => k.t === ':'), 'punctuation.cstar'));
}
{
  const t = tokenize('print("hi")');
  check('call: print builtin', hasScope(t.find((k) => k.t === 'print'), 'support.function.cstar'));
  check('call: string token', hasScope(t.find((k) => k.t === '"hi"'), 'string.quoted.double.cstar'));
  check('call: open paren punctuation', hasScope(t.find((k) => k.t === '('), 'punctuation.cstar'));
}
{
  const t = tokenize('s = "it\'s"');
  check('string with apostrophe stays one token',
    hasScope(t.find((k) => k.t === '"it\'s"'), 'string.quoted.double.cstar'));
}
{
  const t = tokenize('# comment if x');
  check('# comment token covers line', hasScope(t.find((k) => k.t === '# comment if x'), 'comment.line.number-sign.cstar'));
  check('# comment hides keyword if', !anyScope(t.filter((k) => k.t === 'if'), 'keyword.control.cstar'));
}
{
  const t = tokenize('// note while y');
  check('// comment token covers line', hasScope(t.find((k) => k.t === '// note while y'), 'comment.line.double-slash.cstar'));
}
{
  const t = tokenize('x = True');
  check('True constant scoped', hasScope(t.find((k) => k.t === 'True'), 'constant.language.cstar'));
}
{
  const t = tokenize('a and b');
  check('and keyword.other scoped', hasScope(t.find((k) => k.t === 'and'), 'keyword.other.cstar'));
}
{
  const t = tokenize('return x');
  check('return keyword scoped', hasScope(t.find((k) => k.t === 'return'), 'keyword.control.cstar'));
}
{
  const t = tokenize('if a: print(a)');
  check('single-line body: if keyword', hasScope(t.find((k) => k.t === 'if'), 'keyword.control.cstar'));
  check('single-line body: colon punctuation', hasScope(t.find((k) => k.t === ':'), 'punctuation.cstar'));
  check('single-line body: print builtin', hasScope(t.find((k) => k.t === 'print'), 'support.function.cstar'));
}
{
  const t = tokenize('pass');
  check('pass keyword.other scoped', hasScope(t.find((k) => k.t === 'pass'), 'keyword.other.cstar'));
}
{
  const t = tokenize('x = 3.14');
  check('float is a single number token', hasScope(t.find((k) => k.t === '3.14'), 'constant.numeric.cstar'));
  check('float: no stray dot token', tokensWithText('x = 3.14', '.').length === 0);
}

// ---------------------------------------------------------------------------
section('snippets (M1 + 2A)');

const SNIPPET_FIRST_LINE = {
  'function': '${1:name}(${2:args}):',
  'main': 'main:',
  'print': 'print(${1:value})$0',
  'return': 'return ${1:value}$0',
  'if': 'if ${1:condition}:',
  'if-elif-else': 'if ${1:condition}:',
  'if-membership': 'if ${1:item} in ${2:haystack}:',
  'while': 'while ${1:condition}:',
  'for-range': 'for ${1:i} in range(${2:stop}):',
  'for-collection': 'for ${1:item} in ${2:collection}:',
  'switch': 'switch ${1:value}:',
  'pass': 'pass$0',
};
for (const [key, firstLine] of Object.entries(SNIPPET_FIRST_LINE)) {
  const sn = snippets[key];
  check(`snippet ${key} exists`, !!sn);
  if (!sn) continue;
  check(`snippet ${key} has prefix`, typeof sn.prefix === 'string' && sn.prefix.length > 0);
  check(`snippet ${key} has non-empty body`, Array.isArray(sn.body) && sn.body.length > 0
    && sn.body.every((l) => typeof l === 'string'));
  check(`snippet ${key} has description`, typeof sn.description === 'string' && sn.description.length > 0);
  check(`snippet ${key} first body line`, Array.isArray(sn.body) && sn.body[0] === firstLine);
}
check('package contributes snippets for cstar',
  Array.isArray(pkg.contributes.snippets) && pkg.contributes.snippets.length === 1
  && pkg.contributes.snippets[0].language === 'cstar');

// ---------------------------------------------------------------------------
section('completion provider (M1 + 2A)');

check('completion provider registered on activation',
  typeof captured.provider === 'function'
  || (captured.provider && typeof captured.provider.provideCompletionItems === 'function'));
check('provider selector targets cstar language',
  !!captured.selector && captured.selector.language === 'cstar');

{
  const items = completions('x = 1', 5);
  const A2_DOC_KEYWORDS = [
    'main', 'return', 'True', 'False', 'None',
    'if', 'elif', 'else', 'for', 'while', 'break', 'continue',
    'switch', 'case', 'pass', 'and', 'or', 'not', 'in', '->',
  ];
  for (const kw of A2_DOC_KEYWORDS) {
    const it = findItem(items, kw);
    check(`completion: keyword ${kw} offered`, !!it);
    if (it) {
      check(`completion: ${kw} has Keyword kind`, it.kind === fakeVscode.CompletionItemKind.Keyword);
      check(`completion: ${kw} has documentation`, docText(it).length > 0);
    }
  }
  const arrow = findItem(items, '->');
  check('completion: -> offered with a retirement note', !!arrow);
  if (arrow) {
    const d = docText(arrow).toLowerCase();
    check('completion: -> documents the retirement',
      d.indexOf('not an operator') !== -1 && d.indexOf('f(args)') !== -1
      && d.indexOf('name():') !== -1);
  }
  const p = findItem(items, 'print');
  check('completion: print offered as Function', !!p && p.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: print snippet insert', !!p && snippetText(p) === 'print(${1:value})');
  check('completion: print detail is builtin function', !!p && p.detail === 'builtin function');
  const r = findItem(items, 'range');
  check('completion: range offered as Function', !!r && r.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: range snippet insert', !!r && snippetText(r) === 'range(${1:stop})');
  check('completion: range docs mention exclusive stop', !!r && docText(r).indexOf('exclusive') !== -1);
}
{
  // Reserved words in the document must not appear as plain variables.
  const items = completions('if = 1\nprint = 2\nrange = 3\npass = 4', 35);
  for (const w of ['if', 'print', 'range', 'pass']) {
    const asVar = items.find((i) => labelOf(i) === w && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`completion: reserved ${w} not offered as variable`, !asVar);
  }
}
{
  const src = 'foo(a):\n    return a\nbar = foo\n';
  const items = completions(src, src.length);
  check('completion: document function foo offered', !!findItem(items, 'foo'));
  const foo = findItem(items, 'foo');
  check('completion: foo offered as function (declared)', !!foo && foo.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: document variable bar offered', !!findItem(items, 'bar'));
  check('completion: unknown word baz not required', items.length > 0);
}

// ---------------------------------------------------------------------------
section('package.json contributions');

check('name is cstar-lang', pkg.name === 'cstar-lang');
check('displayName is cstar Language', pkg.displayName === 'cstar Language');
check('publisher is cstar-lang', pkg.publisher === 'cstar-lang');
check('main points at src/extension.js', pkg.main === './src/extension.js');
check('main file exists', fileExists('src/extension.js'));
check('activation event onLanguage:cstar',
  Array.isArray(pkg.activationEvents) && pkg.activationEvents.indexOf('onLanguage:cstar') !== -1);
const lang = pkg.contributes.languages && pkg.contributes.languages[0];
check('language id is cstar', !!lang && lang.id === 'cstar');
check('language has .cst', !!lang && lang.extensions.indexOf('.cst') !== -1);
check('language has no .pen (removed in 0.4)', !!lang && lang.extensions.indexOf('.pen') === -1);
check('language has no .pent (removed in 0.4)', !!lang && lang.extensions.indexOf('.pent') === -1);
check('language has only .cst', !!lang && lang.extensions.length === 1);
check('language configuration path', !!lang && fileExists(lang.configuration.replace('./', '')));
const gr = pkg.contributes.grammars && pkg.contributes.grammars[0];
check('grammar contribution scope source.cstar', !!gr && gr.scopeName === 'source.cstar');
check('grammar contribution path exists', !!gr && fileExists(gr.path.replace('./', '')));
const sn = pkg.contributes.snippets && pkg.contributes.snippets[0];
check('snippet contribution path exists', !!sn && fileExists(sn.path.replace('./', '')));
check('tabSize default 4',
  pkg.contributes.configurationDefaults
  && pkg.contributes.configurationDefaults['[cstar]']['editor.tabSize'] === 4);
check('package keywords mention cstar',
  Array.isArray(pkg.keywords) && pkg.keywords.indexOf('cstar') !== -1);

// ---------------------------------------------------------------------------
section('language-configuration.json');

check('line comment is #', langCfg.comments.lineComment === '#');
check('block comment /* */',
  Array.isArray(langCfg.comments.blockComment)
  && langCfg.comments.blockComment.join('') === '/**/');
for (const pair of [['(', ')'], ['[', ']'], ['{', '}']]) {
  check(`brackets ${pair.join('')}`, langCfg.brackets.some((p) => p[0] === pair[0] && p[1] === pair[1]));
}
for (const open of ['(', '[', '{', '"']) {
  check(`autoClosingPairs ${open}`, langCfg.autoClosingPairs.some((p) => (typeof p === 'string' ? p === open : p.open === open)));
}
const inc = new RegExp(langCfg.indentationRules.increaseIndentPattern);
check('increaseIndent: if x:', inc.test('if x:'));
check('increaseIndent: elif x:', inc.test('elif x:'));
check('increaseIndent: else:', inc.test('else:'));
check('increaseIndent: while x:', inc.test('while x:'));
check('increaseIndent: for header', inc.test('for i in range(3):'));
check('increaseIndent: switch v:', inc.test('switch v:'));
check('increaseIndent: case 1:', inc.test('case 1:'));
check('increaseIndent: f(a):', inc.test('f(a):'));
check('increaseIndent: greet():', inc.test('greet():'));
check('increaseIndent: bare greet: is not a declaration', !inc.test('greet:'));
check('increaseIndent: main:', inc.test('main:'));
check('increaseIndent: plain stmt not indented', !inc.test('x = 1'));
check('increaseIndent: call stmt not indented', !inc.test('foo(bar)'));
check('increaseIndent: commented line not indented', !inc.test('# if x:'));
const dec = new RegExp(langCfg.indentationRules.decreaseIndentPattern);
check('decreaseIndent: else:', dec.test('else:'));
check('decreaseIndent: elif:', dec.test('elif:'));
check('decreaseIndent: case 1:', dec.test('case 1:'));
check('decreaseIndent: if x: not dedented', !dec.test('if x:'));
check('wordPattern defined', typeof langCfg.wordPattern === 'string' && langCfg.wordPattern.length > 0);

// ---------------------------------------------------------------------------
section('README');

check('README documents syntax coloring', readme.indexOf('Syntax coloring') !== -1);
check('README documents autocomplete', readme.indexOf('Autocomplete') !== -1);
check('README documents snippets', readme.indexOf('Snippets') !== -1);
check('README documents live diagnostics', readme.indexOf('Live error squiggles') !== -1);

// ===========================================================================
// Stage 2B surface (collections / Text / Bytes / functions)
// ===========================================================================

section('2B grammar structure');

for (const inc of ['bytes', 'keywords-declaration', 'method-call', 'subscript']) {
  check(`root patterns include #${inc}`, rootIncludeNames.indexOf('#' + inc) !== -1);
  check(`repository has #${inc}`, !!grammar.repository[inc]);
}
const BUILTINS_ALL = [
  'print', 'range', 'len', 'str', 'int', 'float', 'bool', 'type', 'encode', 'decode', 'set',
];
for (const b of BUILTINS_ALL) {
  check(`builtin rule matches ${b}()`, ruleMatches('builtin', b + '()'));
}
check('builtin rule: bare `set` is not builtin', !ruleMatches('builtin', 'set'));
check('builtin rule: `setting()` is not builtin', !ruleMatches('builtin', 'setting()'));
check('builtin rule: `lint()` is not builtin', !ruleMatches('builtin', 'lint()'));
check('builtin rule: `decodes()` is not builtin', !ruleMatches('builtin', 'decodes()'));
const punctSrc = grammar.repository.punctuation.match;
for (const pch of ['(', ')', '[', ']', '{', '}', ',', ':', '.']) {
  check(`punctuation rule matches ${pch}`, new RegExp('^(?:' + punctSrc + ')$').test(pch));
}
const asg2 = new RegExp(grammar.repository.assignment.match, 'd');
check('assignment matches `xs[0] = 1`', asg2.test('xs[0] = 1'));
check('assignment matches `xs[i] += v`', asg2.test('xs[i] += v'));
check('assignment matches `m[k] = v`', asg2.test('m[k] = v'));
check('assignment still rejects `xs[0] == 1`', !asg2.test('xs[0] == 1'));
check('assignment still rejects `x == 1`', !asg2.test('x == 1'));
const mcSrc = grammar.repository['method-call'].match;
check('method-call rule matches `.append()`',
  new RegExp(mcSrc).test('.append()'));
check('method-call rule does not match `append()`',
  !new RegExp(mcSrc).test('append()'));
check('method-call name capture is variable.function',
  grammar.repository['method-call'].captures['2'].name === 'variable.function.cstar');

section('2B keywords (global/nonlocal)');

check('keywords-declaration matches global', ruleMatches('keywords-declaration', 'global'));
check('keywords-declaration matches nonlocal', ruleMatches('keywords-declaration', 'nonlocal'));
check('word boundary: `globalx` is not a keyword', !ruleMatches('keywords-declaration', 'globalx'));
check('word boundary: `nonlocality` is not a keyword', !ruleMatches('keywords-declaration', 'nonlocality'));
check('keywords-declaration scope is storage.modifier.cstar',
  grammar.repository['keywords-declaration'].name === 'storage.modifier.cstar');
{
  const t = tokenize('global count');
  const g = t.find((k) => k.t === 'global');
  check('`global count`: global is storage.modifier', hasScope(g, 'storage.modifier.cstar'));
  check('`global count`: not mis-scoped keyword.control', !hasScope(g, 'keyword.control.cstar'));
}
{
  const t = tokenize('global a, b');
  check('`global a, b`: global scoped',
    hasScope(t.find((k) => k.t === 'global'), 'storage.modifier.cstar'));
  check('`global a, b`: comma is plain punctuation',
    hasScope(t.find((k) => k.t === ','), 'punctuation.cstar'));
  check('`global a, b`: no slice scope introduced',
    t.every((k) => !hasScope(k, 'meta.subscript.slice.cstar')));
}
{
  const t = tokenize('nonlocal a, b');
  check('`nonlocal a, b`: nonlocal scoped',
    hasScope(t.find((k) => k.t === 'nonlocal'), 'storage.modifier.cstar'));
  check('`nonlocal a, b`: comma is plain punctuation',
    hasScope(t.find((k) => k.t === ','), 'punctuation.cstar'));
}

section('2B bytes literals');

check('bytes rule scope is string.quoted.double.bytes.cstar',
  grammar.repository.bytes.name === 'string.quoted.double.bytes.cstar');
const bytesBegin = new RegExp(grammar.repository.bytes.begin);
check('bytes begin matches b"x"', bytesBegin.test('b"x"'));
check('bytes begin does NOT match `bad`', !bytesBegin.test('bad'));
check('bytes begin does NOT match bare `b`', !bytesBegin.test('b'));
check('bytes begin does NOT match `b "x"` (space)', !bytesBegin.test('b "x"'));
check('bytes begin does NOT match `cab"x"`', !bytesBegin.test('cab"x"'));
check('bytes begin does NOT match `2b"x"`', !bytesBegin.test('2b"x"'));
{
  const t = tokenize('b"x"');
  const bt = t.find((k) => k.s === 0 && k.e === 4);
  check('`b"x"` tokenizes as one bytes literal', !!bt && bt.t === 'b"x"');
  check('`b"x"` carries the bytes scope', hasScope(bt, 'string.quoted.double.bytes.cstar'));
}
{
  const t = tokenize('bad = 1');
  const bad = t.find((k) => k.t === 'bad');
  check('`bad` is an identifier, not a string',
    !!bad && !bad.scopes.some((s) => s.indexOf('string') !== -1));
}
{
  const t = tokenize('b = 1');
  check('`b = 1`: no bytes literal at line start',
    t.every((k) => (k.s === 0 ? !k.scopes.some((s) => s.indexOf('string') !== -1) : true)));
}
{
  const t = tokenize('b "x"');
  const strTok = t.find((k) => k.t === '"x"');
  check('`b "x"`: string starts at the quote (index 2)', !!strTok && strTok.s === 2);
  check('`b "x"`: no bytes scope anywhere',
    t.every((k) => !hasScope(k, 'string.quoted.double.bytes.cstar')));
}
{
  const t = tokenize('x = b"\\x41"');
  const bt = t.find((k) => k.t === 'b"\\x41"');
  check('`b"\\x41"` tokenizes as one bytes literal', !!bt);
  check('`b"\\x41"` carries the bytes scope', hasScope(bt, 'string.quoted.double.bytes.cstar'));
  check('`\\x41` is scoped as escape',
    hasScope(t.find((k) => k.t === '\\x41'), 'constant.character.escape.cstar'));
}
{
  const t = tokenize('print((b"hi"))');
  check('bytes argument tokenizes',
    hasScope(t.find((k) => k.t === 'b"hi"'), 'string.quoted.double.bytes.cstar'));
  check('grouping parens still punctuation',
    hasScope(t.find((k) => k.t === '('), 'punctuation.cstar'));
}
{
  const t = tokenize('x = "a\\0b"');
  check('`\\0` escape scoped in text string',
    hasScope(t.find((k) => k.t === '\\0'), 'constant.character.escape.cstar'));
}

section('2B slices');

const SLICE_FORMS = ['a[1:2]', 'x = a[:2]', 'x = a[1:]', 'x = a[1:2:3]', 'x = a[:]'];
for (const line of SLICE_FORMS) {
  const t = tokenize(line);
  const region = t.find((k) => hasScope(k, 'meta.subscript.slice.cstar') && k.t[0] === '[');
  check(`slice \`${line}\`: bracket region scoped`, !!region);
  const colons = t.filter((k) => k.t === ':');
  check(`slice \`${line}\`: colon present`, colons.length > 0);
  check(`slice \`${line}\`: colons are slice operators`,
    colons.length > 0 && colons.every((c) => hasScope(c, 'keyword.operator.slice.cstar')
      && hasScope(c, 'meta.subscript.slice.cstar')));
}
{
  const t = tokenize('t[0]');
  const idx = t.find((k) => k.t === '[');
  check('plain index: bracket is punctuation, not slice',
    !!idx && hasScope(idx, 'punctuation.cstar') && !hasScope(idx, 'meta.subscript.slice.cstar'));
  check('plain index: no colon token at all', t.every((k) => k.t !== ':'));
}
{
  const t = tokenize('if x:');
  const c = t.find((k) => k.t === ':');
  check('statement colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('case 1:');
  const c = t.find((k) => k.t === ':');
  check('case colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('while x:');
  const c = t.find((k) => k.t === ':');
  check('while colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('m = {"k": v}');
  const c = t.find((k) => k.t === ':');
  check('map-literal colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('print((a[1:2]))');
  check('slice in call: closing paren intact',
    hasScope(t.filter((k) => k.t === ')').pop(), 'punctuation.cstar'));
  check('slice in call: print still builtin',
    hasScope(t.find((k) => k.t === 'print'), 'support.function.cstar'));
  check('slice in call: inner slice scoped',
    hasScope(t.find((k) => k.t === '['), 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('t = "a:b"');
  check('colon inside a string never becomes a slice operator',
    t.filter((k) => k.t === ':').every((c) => !hasScope(c, 'keyword.operator.slice.cstar')));
  check('string with colon stays one token',
    hasScope(t.find((k) => k.t === '"a:b"'), 'string.quoted.double.cstar'));
}
{
  const t = tokenize('xs = [a[1:2], b]');
  check('nested subscript: inner slice scoped',
    t.some((k) => hasScope(k, 'meta.subscript.slice.cstar')));
  check('nested subscript: closing bracket tokenized',
    hasScope(t.filter((k) => k.t === ']').pop(), 'punctuation.cstar')
    || hasScope(t.filter((k) => k.t === ']').pop(), 'punctuation.section.brackets.end.cstar'));
}

section('2B collection literals');

{
  const t = tokenize('xs = []');
  check('`[]`: open bracket punctuation',
    hasScope(t.find((k) => k.t === '['), 'punctuation.cstar'));
  check('`[]`: close bracket punctuation',
    hasScope(t.find((k) => k.t === ']'), 'punctuation.cstar'));
}
{
  const t = tokenize('e = {}');
  check('`{}`: open brace punctuation',
    hasScope(t.find((k) => k.t === '{'), 'punctuation.cstar'));
  check('`{}`: close brace punctuation',
    hasScope(t.find((k) => k.t === '}'), 'punctuation.cstar'));
}
{
  const t = tokenize('t = ()');
  check('`()` open paren punctuation',
    hasScope(t.find((k) => k.t === '('), 'punctuation.cstar'));
  check('`()` close paren punctuation',
    hasScope(t.find((k) => k.t === ')'), 'punctuation.cstar'));
}
{
  const t = tokenize('xs = [1, 2]');
  check('list literal: comma punctuation',
    hasScope(t.find((k) => k.t === ','), 'punctuation.cstar'));
  check('list literal: first element number',
    hasScope(t.find((k) => k.t === '1'), 'constant.numeric.cstar'));
  check('list literal: second element number',
    hasScope(t.find((k) => k.t === '2'), 'constant.numeric.cstar'));
}
{
  const t = tokenize('s = {1, 2}');
  check('set literal: braces punctuation',
    hasScope(t.find((k) => k.t === '{'), 'punctuation.cstar'));
  check('set literal: elements tokenized',
    hasScope(t.find((k) => k.t === '1'), 'constant.numeric.cstar'));
}
{
  const t = tokenize('m = {"k": v}');
  check('map literal: key string',
    hasScope(t.find((k) => k.t === '"k"'), 'string.quoted.double.cstar'));
  check('map literal: braces punctuation',
    hasScope(t.find((k) => k.t === '{'), 'punctuation.cstar'));
}
{
  const t = tokenize('e = set()');
  check('`set()` is the builtin constructor scope',
    hasScope(t.find((k) => k.t === 'set'), 'support.function.cstar'));
}
{
  // Comma-join needs (and gets) NO special treatment: the comma stays plain
  // punctuation and neither operand is disturbed.
  const t = tokenize('m = "hello", "world"');
  check('comma-join: comma is plain punctuation',
    hasScope(t.find((k) => k.t === ','), 'punctuation.cstar'));
  check('comma-join: first string intact',
    hasScope(t.find((k) => k.t === '"hello"'), 'string.quoted.double.cstar'));
  check('comma-join: second string intact',
    hasScope(t.find((k) => k.t === '"world"'), 'string.quoted.double.cstar'));
  check('comma-join: no slice scope anywhere',
    t.every((k) => !hasScope(k, 'meta.subscript.slice.cstar')));
}
{
  const t = tokenize('xs[0] = 1');
  check('index-assign: target scoped',
    hasScope(t.find((k) => k.t === 'xs'), 'variable.other.readwrite.cstar'));
  check('index-assign: `=` operator',
    hasScope(t.find((k) => k.t === '='), 'keyword.operator.cstar'));
  check('index-assign: index number',
    hasScope(t.find((k) => k.t === '0'), 'constant.numeric.cstar'));
}
{
  const t = tokenize('xs[i] += v');
  check('index compound-assign: target scoped',
    hasScope(t.find((k) => k.t === 'xs'), 'variable.other.readwrite.cstar'));
  check('index compound-assign: `+=` operator',
    hasScope(t.find((k) => k.t === '+='), 'keyword.operator.cstar'));
}

section('2B method-call grammar');

{
  const t = tokenize('xs.append(1)');
  check('`xs.append(1)`: dot has accessor scope',
    hasScope(t.find((k) => k.t === '.'), 'punctuation.accessor.dot.cstar'));
  check('`xs.append(1)`: append is a function-name scope',
    hasScope(t.find((k) => k.t === 'append'), 'variable.function.cstar'));
}
{
  const t = tokenize('b.decode()');
  const dec = t.find((k) => k.t === 'decode');
  check('`b.decode()`: decode scoped as method call, not the builtin',
    !!dec && hasScope(dec, 'variable.function.cstar')
    && !hasScope(dec, 'support.function.cstar'));
}
{
  const t = tokenize('s = set(1)');
  check('bare `set()` still builtin scope in an expression',
    hasScope(t.find((k) => k.t === 'set'), 'support.function.cstar'));
}

section('2B snippets');

check('snippet file has exactly 30 snippets (12 M1/2A + 4 2B + 4 2C + 4 0.2.1 + 3 HTTP + 3 native)',
  Object.keys(snippets).length === 30);
{
  const s = snippets['function-variadic'];
  check('snippet function-variadic exists', !!s);
  if (s) {
    check('function-variadic prefix', s.prefix === 'functionargs');
    check('function-variadic first line',
      s.body[0] === '${1:name}(${2:*args}, ${3:**kwargs}):');
    check('function-variadic declares *args', s.body[0].indexOf('*args') !== -1);
    check('function-variadic declares **kwargs', s.body[0].indexOf('**kwargs') !== -1);
    check('function-variadic indented body', s.body[1] === '\t${0}');
    check('function-variadic description', typeof s.description === 'string'
      && s.description.indexOf('*args') !== -1);
  }
}
{
  const s = snippets['function-nested'];
  check('snippet function-nested exists', !!s);
  if (s) {
    check('function-nested prefix', s.prefix === 'functionnested');
    check('function-nested outer function line', s.body[0] === '${1:outer}():');
    check('function-nested inner nested function line',
      s.body[1] === '\t${2:inner}(${3:args}):');
    check('function-nested description mentions closure/nested',
      typeof s.description === 'string'
      && /closure|nested/.test(s.description));
  }
}
{
  const s = snippets['global'];
  check('snippet global exists', !!s);
  if (s) {
    check('global snippet prefix', s.prefix === 'global');
    check('global snippet body', s.body[0] === 'global ${1:name}$0');
    check('global snippet description mentions module global',
      typeof s.description === 'string' && s.description.indexOf('module global') !== -1);
  }
}
{
  const s = snippets['nonlocal'];
  check('snippet nonlocal exists', !!s);
  if (s) {
    check('nonlocal snippet prefix', s.prefix === 'nonlocal');
    check('nonlocal snippet body', s.body[0] === 'nonlocal ${1:name}$0');
    check('nonlocal snippet description mentions enclosing',
      typeof s.description === 'string' && s.description.indexOf('enclosing') !== -1);
  }
}
check('original 12 snippets still present',
  Object.keys(SNIPPET_FIRST_LINE).every((k) => !!snippets[k]));

section('2B completion provider');

{
  const items = completions('x = 1', 5);
  for (const b of ['len', 'str', 'int', 'float', 'bool', 'type', 'encode', 'decode', 'set']) {
    const it = findItem(items, b);
    check(`2B builtin ${b} offered`, !!it);
    if (it) {
      check(`2B builtin ${b} kind Function`, it.kind === fakeVscode.CompletionItemKind.Function);
      check(`2B builtin ${b} snippet insert`, snippetText(it).indexOf(b + '(') === 0);
      check(`2B builtin ${b} marked call-only/reserved`,
        /builtin function/.test(it.detail) && /reserved/.test(it.detail));
    }
  }
}
{
  const items = completions('x = 1', 5);
  const g = findItem(items, 'global');
  check('global offered as Keyword', !!g && g.kind === fakeVscode.CompletionItemKind.Keyword);
  check('global documented (placement rule)', !!g && /before/.test(docText(g))
    && docText(g).indexOf('global count') !== -1);
  const n = findItem(items, 'nonlocal');
  check('nonlocal offered as Keyword', !!n && n.kind === fakeVscode.CompletionItemKind.Keyword);
  check('nonlocal documented (enclosing binding)', !!n && /enclosing/.test(docText(n)));
}
{
  const items = completions('x = 1', 5);
  const t = findItem(items, 'type');
  const d = t ? docText(t) : '';
  for (const tn of ['none', 'int', 'float', 'bool', 'text', 'bytes', 'list', 'map', 'set', 'tuple', 'function', 'range']) {
    check(`type() doc lists \`${tn}\``, d.indexOf('`' + tn + '`') !== -1);
  }
  check('type() doc lists text (not string as a type name)',
    d.indexOf('`text`') !== -1 && d.indexOf('`string`') === -1);
}
{
  const items = completions('len = 1\nset = 2\nglobal = 3\ndecode = 4\nnonlocal = 5', 50);
  for (const w of ['len', 'set', 'global', 'decode', 'nonlocal']) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`2B reserved name ${w} not offered as variable`, !asVar);
  }
}
const EXPECTED_METHODS = [
  'append', 'insert', 'index', 'reverse', 'pop', 'remove', 'clear',
  'get', 'keys', 'values', 'items',
  'add', 'discard',
  'upper', 'lower', 'split', 'join', 'find', 'replace', 'strip', 'starts_with', 'ends_with',
  'decode',
  // buffer (0.5, SPEC §15.5) and process (0.5, SPEC §15.6)
  'read', 'write', 'ptr', 'close',
  // socket and listener (0.6, SPEC §5.11.12)
  'send', 'recv', 'shutdown', 'set_timeout', 'accept',
  // event loop (0.6, SPEC §5.11.13)
  'on_data', 'on_error', 'on_accept', 'end', 'cancel',
  // HTTP server (0.6, SPEC §5.11.14)
  'route', 'listen', 'static', 'json', 'text',
  ...['u8', 'i8', 'u16', 'i16', 'u32', 'i32', 'u64', 'i64', 'f32', 'f64'].flatMap((t) =>
    (t.endsWith('8') ? [''] : ['', '_be']).flatMap((be) => ['read_' + t + be, 'write_' + t + be])),
];
{
  const items = completions('xs.', 3);
  for (const m of EXPECTED_METHODS) {
    const it = items.find((i) => labelOf(i) === m);
    check(`method ${m} offered after dot`, !!it);
    if (it) {
      check(`method ${m} kind Method`, it.kind === fakeVscode.CompletionItemKind.Method);
      check(`method ${m} documented`, docText(it).length > 0);
    }
  }
  const labels = items.filter((i) => i.kind === fakeVscode.CompletionItemKind.Method)
    .map(labelOf).sort();
  check('method surface is exactly the contract list (no extras)',
    labels.join(',') === EXPECTED_METHODS.slice().sort().join(','));
  const append = items.find((i) => labelOf(i) === 'append');
  check('append detail names list', !!append && /list/.test(append.detail));
  const sw = items.find((i) => labelOf(i) === 'starts_with');
  check('text method is starts_with (not startswith)', !!sw && /text/.test(sw.detail));
  const ew = items.find((i) => labelOf(i) === 'ends_with');
  check('text method is ends_with (not endswith)', !!ew && /text/.test(ew.detail));
  const dec = items.find((i) => labelOf(i) === 'decode');
  check('decode method detail names bytes', !!dec && /bytes/.test(dec.detail));
  const get = items.find((i) => labelOf(i) === 'get');
  check('get method detail names map', !!get && /map/.test(get.detail));
}
{
  const items = completions('xs.app', 6);
  const append = items.find((i) => labelOf(i) === 'append');
  check('partial word after dot still offers append',
    !!append && append.kind === fakeVscode.CompletionItemKind.Method);
}
{
  const items = completions('f().', 4);
  check('method access on a call result offers methods',
    items.some((i) => i.kind === fakeVscode.CompletionItemKind.Method));
}
{
  const items = completions('x = 1.5', 7);
  check('float literal does NOT trigger method completions',
    !items.some((i) => i.kind === fakeVscode.CompletionItemKind.Method));
}
{
  const items = completions('x = 1', 5);
  check('no method completions outside dot context',
    !items.some((i) => i.kind === fakeVscode.CompletionItemKind.Method));
}
check('provider registered with `.` trigger character',
  Array.isArray(captured.triggers) && captured.triggers.indexOf('.') !== -1);

section('2B README');

check('README mentions bytes literals', readme.indexOf('b"..."') !== -1);
check('README mentions global/nonlocal', readme.indexOf('`global`/`nonlocal`') !== -1);
check('README mentions slice forms', readme.indexOf('a[1:2]') !== -1);
check('README mentions method names', readme.indexOf('starts_with') !== -1);
check('README documents the smoke script', readme.indexOf('test/smoke.js') !== -1);

// ===========================================================================
// Stage 2C surface (garbage collection / exceptions / classes / identity)
// ===========================================================================

section('2C grammar structure');

for (const inc of ['class-definition', 'attribute']) {
  check(`root patterns include #${inc}`, rootIncludeNames.indexOf('#' + inc) !== -1);
  check(`repository has #${inc}`, !!grammar.repository[inc]);
}
check('builtin rule matches collect()', ruleMatches('builtin', 'collect()'));
check('builtin rule: bare `collect` is not builtin', !ruleMatches('builtin', 'collect'));
check('builtin rule: `collector(` is not builtin', !ruleMatches('builtin', 'collector('));
for (const kw of ['try', 'except', 'finally', 'raise']) {
  check(`keywords-control matches ${kw}`, ruleMatches('keywords-control', kw));
}
check('keywords-control word boundary: `tryx` is not a keyword',
  !ruleMatches('keywords-control', 'tryx'));
check('keywords-control word boundary: `raiseError` is not a keyword',
  !ruleMatches('keywords-control', 'raiseError'));
for (const kw of ['as', 'is']) {
  check(`keywords-other matches ${kw}`, ruleMatches('keywords-other', kw));
}
check('keywords-other word boundary: `aside` is not a keyword',
  !ruleMatches('keywords-other', 'aside'));
check('keywords-other word boundary: `island` is not a keyword',
  !ruleMatches('keywords-other', 'island'));
{
  const cd = grammar.repository['class-definition'];
  check('class-definition captures the class keyword',
    cd.captures['2'].name === 'storage.type.class.cstar');
  check('class-definition captures the class name',
    cd.captures['4'].name === 'entity.name.class.cstar');
  check('class-definition matches `class Point:`-style line',
    new RegExp(cd.match).test('class Point:'));
  check('class-definition does not match a mid-line word',
    !new RegExp('^(?:' + cd.match + ')$').test('x = classy'));
  const at = grammar.repository['attribute'];
  check('attribute rule captures member name',
    at.captures['2'].name === 'variable.other.member.cstar');
  check('attribute rule matches bare `.nope`', new RegExp(at.match).test('.nope'));
  {
    // Method calls are pre-empted by the earlier #method-call include, so
    // this is checked behaviorally (the isolated regex alone backtracks).
    const t = tokenize('xs.append(1)');
    check('`.append()` is method-call scope, not a bare attribute',
      hasScope(t.find((k) => k.t === 'append'), 'variable.function.cstar')
      && !hasScope(t.find((k) => k.t === 'append'), 'variable.other.member.cstar'));
  }
}

section('2C tokenizer behavior');

{
  const t = tokenize('class Point:');
  check('`class Point:`: class keyword scoped',
    hasScope(t.find((k) => k.t === 'class'), 'storage.type.class.cstar'));
  check('`class Point:`: name is entity.name.class',
    hasScope(t.find((k) => k.t === 'Point'), 'entity.name.class.cstar'));
  const c = t.find((k) => k.t === ':');
  check('`class Point:`: colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('try:');
  check('`try:`: try is control keyword',
    hasScope(t.find((k) => k.t === 'try'), 'keyword.control.cstar'));
  const c = t.find((k) => k.t === ':');
  check('`try:`: colon is punctuation', !!c && hasScope(c, 'punctuation.cstar'));
}
{
  const t = tokenize('except ValueError as e:');
  check('except is control keyword',
    hasScope(t.find((k) => k.t === 'except'), 'keyword.control.cstar'));
  check('as is keyword.other',
    hasScope(t.find((k) => k.t === 'as'), 'keyword.other.cstar'));
  const c = t.find((k) => k.t === ':');
  check('except colon is punctuation, not slice',
    !!c && hasScope(c, 'punctuation.cstar') && !hasScope(c, 'meta.subscript.slice.cstar'));
}
{
  const t = tokenize('raise ValueError');
  check('raise is control keyword',
    hasScope(t.find((k) => k.t === 'raise'), 'keyword.control.cstar'));
}
{
  const t = tokenize('if a is b:');
  check('`is` inside a condition is keyword.other',
    hasScope(t.find((k) => k.t === 'is'), 'keyword.other.cstar'));
}
{
  const t = tokenize('p.x');
  check('`p.x`: dot has accessor scope',
    hasScope(t.find((k) => k.t === '.'), 'punctuation.accessor.dot.cstar'));
  check('`p.x`: member is variable.other.member',
    hasScope(t.find((k) => k.t === 'x'), 'variable.other.member.cstar'));
  check('`p.x` bare: member is NOT scoped as a function name',
    !hasScope(t.find((k) => k.t === 'x'), 'variable.function.cstar'));
}
{
  const t = tokenize('p.x = 1');
  const asg = new RegExp(grammar.repository.assignment.match, 'd');
  check('assignment rule matches dotted target `p.x = 1`', asg.test('p.x = 1'));
  check('`p.x = 1`: whole dotted target scoped readwrite',
    t.some((k) => k.t === 'p.x'
      && hasScope(k, 'variable.other.readwrite.cstar')));
  check('`p.x = 1`: `=` operator scoped',
    hasScope(t.find((k) => k.t === '='), 'keyword.operator.cstar'));
}
{
  const t = tokenize('n = collect()');
  check('`collect()` gets the builtin scope',
    hasScope(t.find((k) => k.t === 'collect'), 'support.function.cstar'));
}

section('2C snippets');

{
  const s = snippets['class'];
  check('snippet class exists', !!s);
  if (s) {
    check('class snippet prefix', s.prefix === 'class');
    check('class snippet first line', s.body[0] === 'class ${1:Name}:');
    check('class snippet has a method with self',
      s.body[1].indexOf('(') !== -1 && s.body[1].indexOf('self') !== -1);
    check('class snippet indented body', s.body[2] === '\t\t${0}');
    check('class snippet description mentions methods/instances',
      typeof s.description === 'string' && /methods|instances/.test(s.description));
  }
}
{
  const s = snippets['init'];
  check('snippet init exists', !!s);
  if (s) {
    check('init snippet prefix', s.prefix === 'init');
    check('init snippet first line', s.body[0] === '__init__(self, ${1:args}):');
    check('init snippet description mentions constructor',
      typeof s.description === 'string' && s.description.indexOf('constructor') !== -1);
  }
}
{
  const s = snippets['try-except'];
  check('snippet try-except exists', !!s);
  if (s) {
    check('try snippet prefix', s.prefix === 'try');
    check('try snippet first line', s.body[0] === 'try:');
    check('try snippet has except-as binding',
      s.body[2].indexOf('except') !== -1 && s.body[2].indexOf(' as ') !== -1);
    check('try snippet description mentions exact class identity',
      typeof s.description === 'string' && /exact class identity/.test(s.description));
  }
}
{
  const s = snippets['raise'];
  check('snippet raise exists', !!s);
  if (s) {
    check('raise snippet prefix', s.prefix === 'raise');
    check('raise snippet body', s.body[0] === 'raise ${1:expr}$0');
    check('raise snippet description mentions instance/class',
      typeof s.description === 'string' && /instance/.test(s.description));
  }
}
check('all 12 M1/2A + 4 2B + 4 2C snippets present',
  Object.keys(SNIPPET_FIRST_LINE).every((k) => !!snippets[k])
  && !!snippets.class && !!snippets.init
  && !!snippets['try-except'] && !!snippets.raise);

section('2C completion provider');

{
  const items = completions('x = 1', 5);
  const c = findItem(items, 'collect');
  check('collect offered as builtin Function', !!c
    && c.kind === fakeVscode.CompletionItemKind.Function);
  if (c) {
    check('collect snippet insert', snippetText(c).indexOf('collect()') === 0);
    check('collect marked call-only/reserved',
      /builtin function/.test(c.detail) && /reserved/.test(c.detail));
    check('collect documented (freed blocks)',
      /freed/.test(docText(c)));
  }
}
{
  const items = completions('x = 1', 5);
  for (const kw of ['try', 'except', 'finally', 'raise', 'as', 'class', 'is']) {
    const it = findItem(items, kw);
    check(`2C keyword ${kw} offered as Keyword`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Keyword);
    if (it) check(`2C keyword ${kw} documented`, docText(it).length > 0);
  }
  const cls = findItem(items, 'class');
  check('class keyword doc shows a class block', !!cls && docText(cls).indexOf('class Point:') !== -1);
  const tr = findItem(items, 'try');
  check('try keyword doc shows try/except/finally', !!tr
    && docText(tr).indexOf('finally') !== -1 && docText(tr).indexOf('except') !== -1);
  const r = findItem(items, 'raise');
  check('raise keyword doc mentions the TypeError wording', !!r
    && docText(r).indexOf('exceptions must be class or instance') !== -1);
  const iso = findItem(items, 'is');
  check('is keyword doc mentions None is None', !!iso && docText(iso).indexOf('None') !== -1);
}
{
  const items = completions('x = 1', 5);
  const t = findItem(items, 'type');
  const d = t ? docText(t) : '';
  for (const tn of ['class', 'method']) {
    check(`type() doc lists \`${tn}\``, d.indexOf('`' + tn + '`') !== -1);
  }
  check('type() doc mentions instance reports its class name',
    d.indexOf('class name') !== -1);
}
{
  const items = completions('class = 1\nis = 2\ncollect = 3\nraise = 4', 38);
  for (const w of ['class', 'is', 'collect', 'raise']) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`2C reserved name ${w} not offered as variable`, !asVar);
  }
}

section('2C language-configuration');

check('increaseIndent: class Point:', inc.test('class Point:'));
check('increaseIndent: try:', inc.test('try:'));
check('increaseIndent: except ValueError as e:', inc.test('except ValueError as e:'));
check('increaseIndent: finally:', inc.test('finally:'));
check('decreaseIndent: except ValueError as e:', dec.test('except ValueError as e:'));
check('decreaseIndent: finally:', dec.test('finally:'));
check('decreaseIndent: raise e: not dedented', !dec.test('raise e:'));

section('2C README');

check('README mentions the 2C exception keywords',
  readme.indexOf('`try`/`except`/`finally`/`raise`') !== -1);
check('README mentions the 2C class/identity keywords',
  readme.indexOf('`class`/`is`') !== -1);
check('README mentions collect', readme.indexOf('collect') !== -1);
check('README mentions 2C snippets', readme.indexOf('`init`') !== -1);

// ===========================================================================
section('post-2C basics: run button + input/time/clock');

// Run command (TODO.txt: "run button not working").
check('extension registers cstar.run command',
  typeof captured.commands['cstar.run'] === 'function');
check('extension registers cstar.toggleLineComment',
  typeof captured.commands['cstar.toggleLineComment'] === 'function');
check('no pentest.* command registered (removed in 0.4)',
  Object.keys(captured.commands).every((c) => !c.startsWith('pentest.')));
check('no pentest.* command contributed (removed in 0.4)',
  (pkg.contributes.commands || []).every((c) => !c.command.startsWith('pentest.')) &&
  JSON.stringify(pkg.contributes.menus || {}).indexOf('pentest.') === -1 &&
  JSON.stringify(pkg.contributes.keybindings || []).indexOf('pentest.') === -1);
{
  const cmds = (pkg.contributes.commands || []);
  const run = cmds.find((c) => c.command === 'cstar.run');
  check('package contributes cstar.run command', !!run);
  if (run) {
    check('run command has title', typeof run.title === 'string' && run.title.length > 0);
    check('run command has play icon', run.icon === '$(play)');
    check('run command is in the cstar category', run.category === 'cstar');
  }
  const title = ((pkg.contributes.menus || {})['editor/title'] || []);
  const titleRun = title.find((m) => m.command === 'cstar.run');
  check('run button in editor/title', !!titleRun);
  if (titleRun) {
    check('editor/title run button gated to cstar files',
      /resourceLangId == cstar/.test(titleRun.when || ''));
    check('editor/title run button is navigation-grouped',
      /^navigation/.test(titleRun.group || ''));
  }
  const ctx = ((pkg.contributes.menus || {})['editor/context'] || []);
  check('run command in editor/context menu',
    !!ctx.find((m) => m.command === 'cstar.run'));
  const palette = ((pkg.contributes.menus || {})['commandPalette'] || []);
  check('run command in command palette (language-gated)',
    !!palette.find((m) => m.command === 'cstar.run'));
}
check('run implementation spawns `<cli> run` in a cstar terminal',
  extSrc.indexOf("createTerminal('cstar')") !== -1
  && fs.readFileSync(path.join(EXT_ROOT, 'src', 'shell.js'), 'utf8').indexOf("' run '") !== -1);
check('run implementation saves dirty documents first',
  extSrc.indexOf('doc.save()') !== -1);
check('run paths are quoted for the terminal\'s shell',
  extSrc.indexOf('runCommandFor(') !== -1 && extSrc.indexOf('doc.uri.fsPath') !== -1);
// Invoking with no active editor must not throw (info message + return).
check('cstar.run is safe with no active editor', (() => {
  try {
    captured.commands['cstar.run']();
    return true;
  } catch (e) {
    return false;
  }
})());

// 0.2.1: the Run button runs THE FILE THE DEVELOPER IS ON — the resource the
// ▶ button was clicked for (passed by the menu), else the active editor.
check('run resolves the clicked editor resource first',
  extSrc.indexOf('typeof resource.fsPath') !== -1
  && extSrc.indexOf('openTextDocument(resource)') !== -1);
check('run falls back to the active editor document',
  extSrc.indexOf('doc = editor && editor.document') !== -1);
check('run listens for a closed cstar terminal',
  extSrc.indexOf('onDidCloseTerminal') !== -1);
{
  const docOf = (fsPath) => ({
    languageId: 'cstar',
    isUntitled: false,
    isDirty: false,
    version: 1,
    lineCount: 1,
    uri: { fsPath, toString: () => 'file://' + fsPath },
    getText: () => '',
    lineAt: () => ({ text: '' }),
    save: () => true,
  });
  const clicked = docOf('/tmp/opencode/clicked.cst');
  fakeVscode.workspace.textDocuments = [clicked];
  fakeVscode.window.activeTextEditor = undefined;
  captured.commands['cstar.run'](clicked.uri); // menu passes the resource
  const t1 = captured.terminals[0];
  check('resource-arg run executes the clicked file', !!t1
    && t1.sent.length === 1
    && t1.sent[0].indexOf('/tmp/opencode/clicked.cst') !== -1);
  check('resource-arg run shows the terminal', !!t1 && t1.shown >= 1);

  const active = docOf('/tmp/opencode/active.cst');
  fakeVscode.workspace.textDocuments = [];
  fakeVscode.window.activeTextEditor = { document: active };
  captured.commands['cstar.run'](); // palette: no resource argument
  check('active-editor fallback runs the active file', !!t1
    && t1.sent.length === 2
    && t1.sent[1].indexOf('/tmp/opencode/active.cst') !== -1);
  check('repeat runs reuse one terminal', captured.terminals.length === 1);
  fakeVscode.window.activeTextEditor = undefined;
}
{
  // Dirty documents are saved BEFORE execution — `await doc.save()` makes
  // this scenario async, so its final assertions land in `late` below.
  const dirty = {
    languageId: 'cstar',
    isUntitled: false,
    isDirty: true,
    saveCalls: 0,
    uri: {
      fsPath: '/tmp/opencode/dirty.cst',
      toString: () => 'file:///tmp/opencode/dirty.cst',
    },
    getText: () => '',
    lineAt: () => ({ text: '' }),
    save() { this.saveCalls += 1; return Promise.resolve(true); },
  };
  fakeVscode.window.activeTextEditor = { document: dirty };
  const p = captured.commands['cstar.run']();
  check('dirty run saves the document first', dirty.saveCalls === 1);
  late = Promise.resolve(p).then(() => {
    const t = captured.terminals[0];
    check('dirty run executes after the save', !!t
      && t.sent.length === 3
      && t.sent[2].indexOf('/tmp/opencode/dirty.cst') !== -1);
    fakeVscode.window.activeTextEditor = undefined;
  }, (err) => {
    check('dirty run completes without error' + (err ? ` (${err})` : ''), false);
  });
}

// input / time / clock — grammar, completions, reserved-ness, README.
{
  for (const name of ['input', 'time', 'clock']) {
    const t = tokenize(`${name}(x)`);
    const tok = t.find((k) => k.t === name);
    check(`grammar: ${name}(call scoped as builtin)`, !!tok
      && hasScope(tok, 'support.function.cstar'));
  }
  const builtinRule = JSON.stringify(grammar.repository && grammar.repository.builtin
    ? grammar.repository.builtin : grammar);
  check('grammar builtin pattern lists input/time/clock',
    builtinRule.indexOf('input|time|clock') !== -1);
}
{
  const items = completions('x = 1', 5);
  for (const name of ['input', 'time', 'clock']) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} has documentation`, !!it && docText(it).length > 0);
  }
}
{
  const items = completions(
    'input = 1\ntime = 2\nclock = 3\n', 30);
  for (const w of ['input', 'time', 'clock']) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`completion: reserved ${w} not offered as variable`, !asVar);
  }
}
check('README documents the run button', readme.indexOf('Run button') !== -1);
check('README documents input', readme.indexOf('`input()`') !== -1);

// ===========================================================================
section('HTTP builtins: http_get / http_post / url_encode');

// The three libcurl-backed builtins landed in the runtime (semantic.cpp
// is_reserved): http_get(url[, headers]), http_post(url, body[, headers])
// -> text "STATUS\nBODY", and url_encode(text) -> percent-encoded text.
const HTTP_BUILTINS = ['http_get', 'http_post', 'url_encode'];
{
  // Grammar: scoped as builtin before `()`, never bare, no prefix bleed.
  for (const name of HTTP_BUILTINS) {
    const t = tokenize(`${name}(x)`);
    const tok = t.find((k) => k.t === name);
    check(`grammar: ${name}(...) scoped as builtin`, !!tok
      && hasScope(tok, 'support.function.cstar'));
    check(`grammar: bare ${name} not builtin`, !ruleMatches('builtin', name));
    check(`grammar: ${name}x() not builtin`, !ruleMatches('builtin', name + 'x()'));
  }
  const builtinRule = JSON.stringify(grammar.repository.builtin || {});
  check('grammar builtin pattern lists all three HTTP names',
    HTTP_BUILTINS.every((n) => builtinRule.indexOf(n) !== -1));
  check('grammar builtin pattern keeps http_post next to the new pair',
    builtinRule.indexOf('http_post|http_get|url_encode') !== -1);
}
{
  // Completions: Function kind, call-only/reserved detail, docs, snippet.
  const items = completions('x = 1', 5);
  for (const name of HTTP_BUILTINS) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin Function`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} marked call-only/reserved`, !!it
      && /builtin function/.test(it.detail) && /reserved/.test(it.detail));
    check(`completion: ${name} documented`, !!it && docText(it).length > 0);
    check(`completion: ${name} snippet inserts ${name}(...)`, !!it
      && snippetText(it).indexOf(name + '(') === 0);
  }
  const hp = findItem(items, 'http_post');
  check('completion: http_post doc mentions the optional 3rd headers argument',
    !!hp && /headers/.test(docText(hp)) && /3rd/.test(docText(hp)));
  const hg = findItem(items, 'http_get');
  check('completion: http_get doc covers STATUS\\nBODY + optional headers',
    !!hg && /STATUS/.test(docText(hg)) && /BODY/.test(docText(hg))
      && /headers/.test(docText(hg)));
  const ue = findItem(items, 'url_encode');
  check('completion: url_encode doc covers percent-encoding', !!ue
    && /percent/i.test(docText(ue)));
}
{
  // Reserved: never offered as a plain variable when present in the file.
  const src = HTTP_BUILTINS.map((w, i) => `${w} = ${i}`).join('\n') + '\n';
  const items = completions(src, src.length);
  for (const w of HTTP_BUILTINS) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`completion: reserved ${w} not offered as variable`, !asVar);
  }
}
// Source tables carry the names (RESERVED set + BUILTIN_DOCS entries).
check('extension source reserves all three HTTP builtins',
  HTTP_BUILTINS.every((n) => extSrc.indexOf("'" + n + "'") !== -1));
check('extension source documents every HTTP builtin',
  HTTP_BUILTINS.every((n) => new RegExp("'" + n + "':\\s*\\{").test(extSrc)));
// Hover mirrors the docs (placeholders stripped).
{
  const t = hoverText(hover('r = http_get(url\n)', 10));
  check('hover http_get: plain signature + STATUS\\nBODY contract',
    t.indexOf('http_get(url)') !== -1 && /STATUS/.test(t) && t.indexOf('${') === -1);
  const t2 = hoverText(hover('r = url_encode(q\n)', 10));
  check('hover url_encode: percent-encoding contract', /percent/i.test(t2));
  const t3 = hoverText(hover('r = http_post(u, b\n)', 10));
  check('hover http_post: headers mentioned', /headers/.test(t3));
}
// Snippets for the three builtins.
{
  const expected = {
    'http-get': { prefix: 'httpget', first: '${1:resp} = http_get(${2:url})$0' },
    'http-post': { prefix: 'httppost', first: '${1:resp} = http_post(${2:url}, ${3:body})$0' },
    'url-encode': { prefix: 'urlencode', first: '${1:enc} = url_encode(${2:text})$0' },
  };
  for (const [key, exp] of Object.entries(expected)) {
    const s = snippets[key];
    check(`snippet ${key} exists`, !!s);
    if (!s) continue;
    check(`snippet ${key} prefix`, s.prefix === exp.prefix);
    check(`snippet ${key} first body line`, s.body[0] === exp.first);
    check(`snippet ${key} has prefix/body/description shape`,
      typeof s.prefix === 'string' && Array.isArray(s.body) && s.body.length > 0
      && typeof s.description === 'string' && s.description.length > 0);
  }
}

// ===========================================================================
section('0.4.0: args / env (shadowable builtins, SPEC §3.5, §5.11.10)');

// args() and env(name[, default]) are builtins but NOT reserved: a binding
// named args/env wins, so `*args` and `env = …` stay ordinary names.
const SHADOWABLE = ['args', 'env'];
{
  for (const name of SHADOWABLE) {
    const t = tokenize(`${name}(x)`);
    const tok = t.find((k) => k.t === name);
    check(`grammar: ${name}(...) scoped as builtin`, !!tok
      && hasScope(tok, 'support.function.cstar'));
    check(`grammar: bare ${name} not builtin`, !ruleMatches('builtin', name));
    check(`grammar: ${name}x() not builtin`, !ruleMatches('builtin', name + 'x()'));
  }
  const items = completions('x = 1', 5);
  for (const name of SHADOWABLE) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin Function`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} marked shadowable, not reserved`, !!it
      && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
    check(`completion: ${name} doc cites SPEC §5.11.10`, !!it
      && /§5\.11\.10/.test(docText(it)));
  }
  check('completion: args doc says the program name is left out', /program name/
    .test(docText(findItem(items, 'args'))));
  check('completion: env doc names the default and the TypeError',
    /default/.test(docText(findItem(items, 'env')))
      && /env\(\) expects text name/.test(docText(findItem(items, 'env'))));
}
{
  // Not reserved: a file binding named args/env is offered as a variable.
  const src = 'count(*args):\n    return len(args)\nenv = 1\n';
  const items = completions(src, src.length);
  for (const w of SHADOWABLE) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`completion: user binding ${w} offered as a variable`, !!asVar);
  }
  check('extension source keeps args/env out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'(args|env)'/.test(extSrc));
}
{
  // Hover: the builtin only in call position.
  const t = hoverText(hover('a = args()\n', 5));
  check('hover args(): builtin contract', /list/.test(t) && /§5\.11\.10/.test(t));
  const t2 = hoverText(hover('v = env("HOME")\n', 5));
  check('hover env(...): builtin contract', /default/.test(t2));
  check('hover *args parameter: not the builtin',
    !/§5\.11\.10/.test(hoverText(hover('count(*args):\n', 8))));
  check('hover env variable: not the builtin',
    !/§5\.11\.10/.test(hoverText(hover('env = 1\n', 1))));
}

// ===========================================================================
section('0.2.1: variable. cross-scope access');

check('root patterns include #varqual', rootIncludeNames.indexOf('#varqual') !== -1);
check('repository has #varqual', !!grammar.repository.varqual);
{
  const vq = grammar.repository.varqual;
  check('varqual rule scope is meta.variable-access.cstar',
    !!vq && vq.name === 'meta.variable-access.cstar');
  if (vq) {
    check('varqual match covers `variable.owner`', new RegExp(vq.match).test('variable.owner'));
    check('varqual does not match bare `variable`', !new RegExp(vq.match).test('variable'));
    check('varqual keyword capture is keyword.other',
      vq.captures['1'].name === 'keyword.other.cstar');
    check('varqual dot capture is punctuation.accessor.dot',
      vq.captures['2'].name === 'punctuation.accessor.dot.cstar');
    check('varqual qualifier capture is variable.other.qualifier',
      vq.captures['3'].name === 'variable.other.qualifier.cstar');
    check('varqual include precedes #assignment (same-index win)',
      rootIncludeNames.indexOf('#varqual') < rootIncludeNames.indexOf('#assignment'));
  }
}
{
  const t = tokenize('variable.global count');
  check('`variable.global count`: variable is keyword.other',
    hasScope(t.find((k) => k.t === 'variable'), 'keyword.other.cstar'));
  check('`variable.global count`: dot is accessor punctuation',
    hasScope(t.find((k) => k.t === '.'), 'punctuation.accessor.dot.cstar'));
  check('`variable.global count`: global is the qualifier',
    hasScope(t.find((k) => k.t === 'global'), 'variable.other.qualifier.cstar'));
}
{
  const t = tokenize('print((variable.owner k))');
  check('`variable.owner` in a call: qualifier scoped',
    hasScope(t.find((k) => k.t === 'owner'), 'variable.other.qualifier.cstar'));
  check('`print()` still builtin in the same line',
    hasScope(t.find((k) => k.t === 'print'), 'support.function.cstar'));
}
{
  const t = tokenize('variable.parent p += 100');
  check('`variable.parent`: parent qualifier scoped',
    hasScope(t.find((k) => k.t === 'parent'), 'variable.other.qualifier.cstar'));
  check('`variable.parent p += 100`: compound operator intact',
    hasScope(t.find((k) => k.t === '+='), 'keyword.operator.cstar'));
}
{
  const t = tokenize('variable = 1');
  check('bare `variable = 1`: identifier, NOT keyword.other (not reserved)',
    !hasScope(t.find((k) => k.t === 'variable'), 'keyword.other.cstar'));
}
{
  const items = completions('variable.', 9);
  const g = findItem(items, 'global');
  check('after `variable.`: global qualifier offered', !!g
    && g.kind === fakeVscode.CompletionItemKind.Keyword);
  check('after `variable.`: global documented (module global)', !!g
    && /module global/.test(docText(g)));
  const p = findItem(items, 'parent');
  check('after `variable.`: parent qualifier offered', !!p
    && p.kind === fakeVscode.CompletionItemKind.Keyword);
  check('after `variable.`: parent documented (enclosing binding)', !!p
    && /enclosing/.test(docText(p)));
  check('after `variable.`: NO method completions',
    !items.some((i) => i.kind === fakeVscode.CompletionItemKind.Method));
}
{
  const src = 'holder:\n    pass\nworker(x):\n    pass\nmain:\n    variable.';
  const items = completions(src, src.length);
  const h = findItem(items, 'holder');
  check('after `variable.`: document function offered as qualifier', !!h
    && h.kind === fakeVscode.CompletionItemKind.Function);
  check('function qualifier detail shows variable.<fn>', !!h
    && /variable\.holder/.test(h.detail));
  check('function qualifier documented (same scope rule)', !!h
    && /share this scope/.test(docText(h)));
  const w = findItem(items, 'worker');
  check('after `variable.`: parameterized function offered as qualifier', !!w
    && w.kind === fakeVscode.CompletionItemKind.Function);
}
{
  const src = 'class C:\n    act(self):\n        pass\nmain:\n    variable.';
  const items = completions(src, src.length);
  check('after `variable.`: class methods are not qualifiers', !findItem(items, 'act'));
}
{
  const items = completions('variable.gl', 11);
  check('partial qualifier `variable.gl` still offers global',
    !!findItem(items, 'global'));
}
{
  const items = completions('x = 1', 5);
  const v = findItem(items, 'variable');
  check('`variable` offered as contextual keyword', !!v
    && v.kind === fakeVscode.CompletionItemKind.Keyword);
  check('`variable` docs list all three forms', !!v
    && docText(v).indexOf('variable.global') !== -1
    && docText(v).indexOf('variable.parent') !== -1
    && docText(v).indexOf('variable.<fn>') !== -1);
  check('`variable` snippet inserts the qualified shape',
    !!v && snippetText(v) === 'variable.${1:global} ${2:name}');
  const asVar = items.find((i) => labelOf(i) === 'variable'
    && i.kind === fakeVscode.CompletionItemKind.Variable);
  check('`variable` not duplicated as a plain variable item', !asVar);
}
{
  const s = snippets.variable;
  check('snippet variable exists', !!s);
  if (s) {
    check('variable snippet prefix', s.prefix === 'variable');
    check('variable snippet first line',
      s.body[0] === 'variable.${1:global} ${2:name}$0');
    check('variable snippet has prefix/body/description shape',
      typeof s.prefix === 'string' && Array.isArray(s.body) && s.body.length > 0
      && typeof s.description === 'string' && s.description.length > 0);
    check('variable snippet description names the three forms + doc',
      /variable\.global/.test(s.description)
      && /variable\.parent/.test(s.description)
      && /cross-scope-access/.test(s.description));
  }
}
check('extension README documents variable.global', readme.indexOf('variable.global') !== -1);
check('extension README documents variable.parent', readme.indexOf('variable.parent') !== -1);
check('extension README documents variable.<fn>', readme.indexOf('variable.<fn>') !== -1);
check('extension source carries the cross-scope docs',
  extSrc.indexOf('VARQUAL_DOC') !== -1
  && extSrc.indexOf('variable.${1:global} ${2:name}') !== -1);

// ===========================================================================
section('0.2.1: Python-parity builtins (SPEC §5.11)');

// The 43 implemented entries + nine always-fail stubs + the rejected trio.
const PARITY_BUILTINS = [
  'abs', 'all', 'any', 'ascii', 'bin', 'bytes', 'callable', 'chr',
  'delattr', 'dict', 'dir', 'divmod', 'enumerate', 'filter', 'format',
  'getattr', 'globals', 'hasattr', 'hash', 'hex', 'id', 'isinstance',
  'iter', 'list', 'locals', 'map', 'max', 'min', 'next', 'oct', 'open',
  'ord', 'pow', 'repr', 'reversed', 'round', 'setattr', 'slice', 'sorted',
  'sum', 'tuple', 'vars', 'zip',
  'breakpoint', 'classmethod', 'help', 'issubclass', 'memoryview',
  'object', 'property', 'staticmethod', 'super',
  'eval', 'exec', 'compile',
];
check('parity set is 55 names', PARITY_BUILTINS.length === 55);

// Grammar: every name scoped as a builtin before `()`, never without one.
for (const name of PARITY_BUILTINS) {
  const tok = tokenize(`${name}(x)`).find((k) => k.t === name);
  check(`grammar: ${name}(call scoped as builtin)`, !!tok
    && hasScope(tok, 'support.function.cstar'));
}
check('grammar: bare `sorted` not builtin', !ruleMatches('builtin', 'sorted'));
check('grammar: `sortedx()` not builtin', !ruleMatches('builtin', 'sortedx()'));
check('grammar: `object()` not swallowed by `objectx` confusion',
  ruleMatches('builtin', 'object()') && !ruleMatches('builtin', 'objectx()'));
{
  const builtinRule = JSON.stringify(grammar.repository.builtin || {});
  check('builtin pattern lists the parity head (abs|all|any|ascii)',
    builtinRule.indexOf('abs|all|any|ascii') !== -1);
  check('builtin pattern lists the stubs (breakpoint|classmethod|help)',
    builtinRule.indexOf('breakpoint|classmethod|help') !== -1);
  check('builtin pattern lists the trio (eval|exec + compile)',
    builtinRule.indexOf('enumerate|eval|exec|filter') !== -1
    && builtinRule.indexOf('chr|compile|delattr') !== -1);
}

// Completions: Function kind, call-only/reserved detail, docs, snippet insert.
{
  const items = completions('x = 1', 5);
  for (const name of PARITY_BUILTINS) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} marked call-only/reserved`, !!it
      && /builtin function/.test(it.detail) && /reserved/.test(it.detail));
    check(`completion: ${name} documented`, !!it && docText(it).length > 0);
    check(`completion: ${name} snippet inserts ${name}(...)`, !!it
      && snippetText(it).indexOf(name + '(') === 0);
  }
}

// Reserved: never offered as a plain variable when it appears in the file.
{
  const src = PARITY_BUILTINS.map((w, i) => `${w} = ${i}`).join('\n') + '\n';
  const items = completions(src, src.length);
  for (const w of PARITY_BUILTINS) {
    const asVar = items.find((i) => labelOf(i) === w
      && i.kind === fakeVscode.CompletionItemKind.Variable);
    check(`reserved: ${w} not offered as variable`, !asVar);
  }
}

// The doc highlights users need to see (contract phrases).
{
  const items = completions('x = 1', 5);
  const docOf = (n) => { const it = findItem(items, n); return it ? docText(it) : ''; };
  check('super docs: always raises RuntimeError', /RuntimeError/.test(docOf('super')));
  check('eval docs: compile-time error', /compile-time/.test(docOf('eval')));
  check('open docs: FileNotFoundError + methods', /FileNotFoundError/.test(docOf('open'))
    && /readline/.test(docOf('open')));
  check('bytes docs: encoding required for text', /encoding/.test(docOf('bytes')));
  check('isinstance docs: exact type match', /exact/.test(docOf('isinstance')));
  check('slice docs: (start, stop, step) tuple', /\(start, stop, step\)/.test(docOf('slice')));
  check('divmod docs: truncating deviation', /truncat/.test(docOf('divmod')));
  check('dir docs: globals table deviation', /globals/.test(docOf('dir')));
  check('sorted docs: stable merge sort', /stable/.test(docOf('sorted')));
  check('next docs: StopIteration', /StopIteration/.test(docOf('next')));
}

// 0.2.1 snippets: open / sorted / isinstance.
{
  const expected = {
    'open-loop': { prefix: 'open', first: 'f = open(${1:path})' },
    'sorted': { prefix: 'sorted', first: '${1:result} = sorted(${2:iterable})$0' },
    'isinstance': { prefix: 'isinstance', first: 'if isinstance(${1:value}, ${2:type}):' },
  };
  for (const [key, exp] of Object.entries(expected)) {
    const s = snippets[key];
    check(`snippet ${key} exists`, !!s);
    if (!s) continue;
    check(`snippet ${key} prefix`, s.prefix === exp.prefix);
    check(`snippet ${key} first body line`, s.body[0] === exp.first);
    check(`snippet ${key} has prefix/body/description shape`,
      typeof s.prefix === 'string' && Array.isArray(s.body) && s.body.length > 0
      && typeof s.description === 'string' && s.description.length > 0);
    check(`snippet ${key} description names SPEC §5.11`, /SPEC §5\.11/.test(s.description));
    check(`snippet ${key} not offered as a variable`, !completions(s.prefix + ' = 1\n', 20)
      .find((i) => labelOf(i) === s.prefix && i.kind === fakeVscode.CompletionItemKind.Variable));
  }
}

// Source tables carry the whole set.
check('extension source reserves all 55 parity names',
  PARITY_BUILTINS.every((n) => extSrc.indexOf("'" + n + "'") !== -1));
check('extension source documents every parity builtin',
  PARITY_BUILTINS.every((n) => new RegExp("'" + n + "':\\s*\\{").test(extSrc)));

// README parity row.
check('README documents the Python-parity builtins', /Python-parity/.test(readme));
check('README lists sorted/isinstance/open',
  readme.indexOf('sorted') !== -1 && readme.indexOf('isinstance') !== -1
  && readme.indexOf('`open()`') !== -1);
check('README mentions the unavailable trio', /eval/.test(readme) && /compile/.test(readme));

// ===========================================================================
section('0.2.1: hover provider (docs on pointer-over)');

check('hover provider registered for cstar', !!captured.hoverProvider);

// Builtins: plain signature (placeholders stripped) + contract doc + footer.
{
  const h = hover('xs = sorted(xs\n)', 7);
  const t = hoverText(h);
  check('hover sorted: plain signature', t.indexOf('sorted(iterable)') !== -1);
  check('hover sorted: no snippet placeholders', t.indexOf('${') === -1);
  check('hover sorted: doc mentions stable merge sort', /stable merge sort/.test(t));
  check('hover sorted: footer names call-only + SPEC', /call-only/.test(t) && /SPEC §5\.11/.test(t));
  check('hover sorted: carries a range', !!h && !!h.range);
}
{
  const t = hoverText(hover('print("hi"\n)', 1));
  check('hover print: signature print(value)', t.indexOf('print(value)') !== -1);
}
{
  const t = hoverText(hover('super()\n', 1));
  check('hover stub super: always raises RuntimeError', /RuntimeError/.test(t));
  check('hover stub super: reason mentions inheritance', /inheritance/.test(t));
}
{
  const t = hoverText(hover('eval(src)\n', 1));
  check('hover eval: not available', /not available/.test(t));
  check('hover eval: compile-time error', /compile-time/.test(t));
}

// Keywords and constants.
{
  const t = hoverText(hover('main:\n    pass\n', 1));
  check('hover keyword main: entry-block doc', /entry block/.test(t));
  check('hover keyword True: bool literal', /bool literal/.test(hoverText(hover('x = True\n', 5))));
}

// The twelve builtin exception classes.
{
  const t = hoverText(hover('except TypeError as e:\n', 8));
  check('hover TypeError: wrong-type doc', /Wrong \*\*type\*\*/.test(t));
  check('hover TypeError: footer says exact class identity', /exact class identity/.test(t));
  check('hover TypeError: instances expose .message', /\.message/.test(t));
  check('hover FileNotFoundError: missing-path doc', /path that does not exist/.test(
    hoverText(hover('raise FileNotFoundError\n', 7))));
}
// SPEC §6.10 correction (known issue #5): neither class inherits or
// catches-all — matching is exact identity.
{
  const t = hoverText(hover('raise Exception("x")\n', 8));
  check('hover Exception: exact matching documented', /exact/.test(t));
  check('hover Exception: no inheritance claim', !/Base catchable/.test(t));
}
{
  const t = hoverText(hover('raise RuntimeError("x")\n', 8));
  check('hover RuntimeError: exact matching documented', /exact/.test(t));
  check('hover RuntimeError: no catch-all claim', !/catch-all/.test(t));
}

// Methods: right of a dot — per-type contract; bare identifier — nothing.
{
  const h = hover('xs.append(1\n)', 5);
  const t = hoverText(h);
  check('hover .append: method-of header', /Method of/.test(t));
  check('hover .append: list contract', /`list`/.test(t) && /append one value/.test(t));
  check('hover bare append: not a hover', !hover('append = 1\nprint(append\n)', 21));
}

// `variable.` qualifier form.
{
  const t = hoverText(hover('g = 0\ntick:\n    variable.global g += 1\n', 18));
  check('hover variable: qualifier doc lists variable.global', /variable\.global/.test(t));
  check('hover variable: lists variable.parent', /variable\.parent/.test(t));
}

// User functions and classes: declaration signature + line.
{
  const doc = 'greet(name):\n    print("hi", name\n\ngreet("you"\n))';
  const t = hoverText(hover(doc, 36));   // inside the greet call on line 4
  check('hover user function: declaration signature', t.indexOf('greet(name):') !== -1);
  check('hover user function: declared-at line', /Declared at line 1/.test(t));
}
{
  const doc = 'class Point:\n    __init__(self, x):\n        self.x = x\n\np = Point(1\n)';
  const t = hoverText(hover(doc, 63));
  check('hover user class: declaration signature', t.indexOf('class Point:') !== -1);
  check('hover user class: declared-at line', /Declared at line 1/.test(t));
}

// Plain identifiers have no hover.
{
  const src = 'foo = 1\nprint(foo\n)';
  check('hover plain local: none', !hover(src, src.indexOf('foo', 1)));
}

// README documents hover.
check('README documents Hover', /Pointer-over/.test(readme));

// ===========================================================================
section('SIMD vector builtins: fvec / ivec / fvec_fill / ivec_fill / dot (D-7)');

// Reserved in src/semantic.cpp is_reserved alongside the HTTP builtins;
// the editor must know them too (grammar, completion, hover, RESERVED).
const VEC_BUILTINS = ['fvec', 'ivec', 'fvec_fill', 'ivec_fill', 'dot'];
{
  for (const name of VEC_BUILTINS) {
    const t = tokenize(`${name}(x)`);
    const tok = t.find((k) => k.t === name);
    check(`grammar: ${name}(...) scoped as builtin`, !!tok
      && hasScope(tok, 'support.function.cstar'));
    check(`grammar: bare ${name} not builtin`, !ruleMatches('builtin', name));
    check(`grammar: ${name}x() not builtin`, !ruleMatches('builtin', name + 'x()'));
  }
  const mt = tokenize('v.dot(w)').find((k) => k.t === 'dot');
  check('grammar: v.dot(w) stays a method call, not the builtin',
    !!mt && !hasScope(mt, 'support.function.cstar'));
}
{
  const items = completions('x = 1', 5);
  for (const name of VEC_BUILTINS) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin Function`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} marked call-only/reserved`, !!it
      && /builtin function/.test(it.detail) && /reserved/.test(it.detail));
    check(`completion: ${name} documented`, !!it && docText(it).length > 0);
    check(`completion: ${name} snippet inserts ${name}(...)`, !!it
      && snippetText(it).indexOf(name + '(') === 0);
  }
  const src = VEC_BUILTINS.map((w, i) => `${w} = ${i}`).join('\n') + '\n';
  const items2 = completions(src, src.length);
  for (const w of VEC_BUILTINS) {
    check(`completion: reserved ${w} not offered as variable`,
      !items2.find((i) => labelOf(i) === w && i.kind === fakeVscode.CompletionItemKind.Variable));
  }
}
check('extension source reserves all five vector builtins',
  VEC_BUILTINS.every((n) => extSrc.indexOf("'" + n + "'") !== -1));
check('extension source documents every vector builtin',
  VEC_BUILTINS.every((n) => new RegExp("'" + n + "':\\s*\\{").test(extSrc)));
{
  const s1 = 'v = fvec(xs\n)';
  const t1 = hoverText(hover(s1, s1.indexOf('fvec') + 1));
  check('hover fvec: plain signature + float64 lanes',
    t1.indexOf('fvec(iterable)') !== -1 && /float64/.test(t1) && t1.indexOf('${') === -1);
  const s2 = 'p = dot(a, b\n)';
  const t2 = hoverText(hover(s2, s2.indexOf('dot') + 1));
  check('hover dot: inner product contract', /inner product/.test(t2));
  const s3 = 'z = ivec_fill(4, 0\n)';
  const t3 = hoverText(hover(s3, s3.indexOf('ivec_fill') + 2));
  check('hover ivec_fill: two-argument signature', t3.indexOf('ivec_fill(n, v)') !== -1);
}

// ===========================================================================
section('cstar rename: only cstar names (the Pentest names were removed in 0.4)');
{
  const props = (pkg.contributes.configuration || {}).properties || {};
  for (const k of ['executable', 'diagnostics', 'diagnosticsDelay']) {
    check(`cstar.${k} is contributed`, !!props['cstar.' + k]);
  }
  check('no pentest.* setting contributed',
    Object.keys(props).every((k) => !k.startsWith('pentest.')));
  check('cstar.executable defaults to cstar',
    !!props['cstar.executable'] && props['cstar.executable'].default === 'cstar');
  check('cstar.executable no longer mentions a pentest fallback',
    !!props['cstar.executable'] && props['cstar.executable'].description.indexOf('pentest') === -1);

  // Settings resolution: only cstar.* is read; pentest.* values are ignored.
  const values = { cstar: {}, pentest: {} };
  const asked = [];
  const fakeCfg = (section) => {
    asked.push(section);
    const v = values[section] || {};
    return {
      get: (k, d) => (k in v ? v[k] : d),
      inspect: (k) => (k in v ? { key: section + '.' + k, globalValue: v[k] } : { key: section + '.' + k }),
    };
  };
  const origGetConfiguration = fakeVscode.workspace.getConfiguration;
  fakeVscode.workspace.getConfiguration = fakeCfg;
  const T = ext._test;
  check('no settings: executable defaults to cstar', T.setting('executable', 'cstar') === 'cstar');
  values.pentest = { executable: '/opt/old/pentest', diagnosticsDelay: 900, diagnostics: false };
  check('a pentest.executable value is ignored', T.setting('executable', 'cstar') === 'cstar');
  check('a pentest.diagnosticsDelay value is ignored', T.setting('diagnosticsDelay', 400) === 400);
  check('a pentest.diagnostics value is ignored', T.setting('diagnostics', true) === true);
  check('the pentest configuration section is never read', asked.indexOf('pentest') === -1);
  values.cstar = { executable: '/opt/new/cstar' };
  check('cstar.executable is honoured', T.setting('executable', 'cstar') === '/opt/new/cstar');
  check('an explicit executable path is the only candidate',
    T.cliCandidates().length === 1 && T.cliCandidates()[0] === '/opt/new/cstar');
  values.cstar = {};
  values.pentest = {};
  const cands = T.cliCandidates();
  check('default CLI candidates are cstar locations only',
    cands[0] === 'cstar' && cands.length >= 2 &&
    cands.every((c) => /^cstar(\.exe)?$/.test(c.split(/[\\/]/).pop())));
  fakeVscode.workspace.getConfiguration = origGetConfiguration;

  // Diagnostics: .cst temp copy, CSTAR_PATH only.
  check('diagnostics check a .cst temp copy',
    extSrc.indexOf('cstar-check-') !== -1 && /cstar-check-[^`]*\.cst`/.test(extSrc));
  check('diagnostics pass CSTAR_PATH',
    extSrc.indexOf('CSTAR_PATH: [docDir') !== -1);
  check('diagnostics find the project of the document (SPEC §16.2)',
    extSrc.indexOf('CSTAR_PROJECT: docDir') !== -1);
  check('no PENTEST_PATH anywhere in the extension', extSrc.indexOf('PENTEST_PATH') === -1);

  // Module resolution for hover/completion: .cst only; a .pen module is not found.
  const os = require('os');
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'cstar-smoke-'));
  const savedPentestPath = process.env.PENTEST_PATH;
  try {
    fs.mkdirSync(path.join(tmp, 'lib'));
    fs.mkdirSync(path.join(tmp, 'old'));
    fs.writeFileSync(path.join(tmp, 'lib', 'tool.cst'), 'tag():\n    return 1\n');
    fs.writeFileSync(path.join(tmp, 'lib', 'tool.pen'), 'tag():\n    return 2\n');
    fs.writeFileSync(path.join(tmp, 'lib', 'old.pen'), 'tag():\n    return 3\n');
    fs.writeFileSync(path.join(tmp, 'lib', 'old2.pent'), 'tag():\n    return 4\n');
    fs.writeFileSync(path.join(tmp, 'old', 'viaenv.cst'), 'tag():\n    return 5\n');
    const r1 = T.resolveModule('lib.tool', tmp);
    check('module resolution finds .cst', !!r1 && /tool\.cst$/.test(r1));
    check('a .pen module is not found', T.resolveModule('lib.old', tmp) === null);
    check('a .pent module is not found', T.resolveModule('lib.old2', tmp) === null);

    // Packages (SPEC §16.4): cstar.toml above the document, `path` dependencies.
    const app = path.join(tmp, 'app');
    const pkg = path.join(tmp, 'pkg');
    fs.mkdirSync(path.join(app, 'src'), { recursive: true });
    fs.mkdirSync(path.join(pkg, 'net'), { recursive: true });
    fs.writeFileSync(path.join(app, 'cstar.toml'),
      '\uFEFF[package]\r\nname = "app"\r\n[dependencies]\r\nports = { path = "../pkg" } # c\r\n' +
      'far = { git = "https://h/p", version = "1.0.0" }\r\n');
    for (const f of ['app/__init__.cst', 'app/shared.cst', 'pkg/__init__.cst', 'pkg/tcp.cst',
      'pkg/net/__init__.cst']) fs.writeFileSync(path.join(tmp, f), 'tag():\n    return 1\n');
    const src = path.join(app, 'src');
    const finds = (spec, want) => T.resolveModule(spec, src) === (want && path.join(tmp, want));
    check('import of a package finds its __init__.cst', finds('ports', 'pkg/__init__.cst'));
    check('import of a package module', finds('ports.tcp', 'pkg/tcp.cst'));
    check('import of a package subfolder', finds('ports.net', 'pkg/net/__init__.cst'));
    check('import from the project folder', finds('shared', 'app/shared.cst'));
    check('import by the project\'s own name', finds('app', 'app/__init__.cst'));
    check('a git package that is not installed is not found', finds('far', null));
    const savedCache = process.env.XDG_CACHE_HOME;
    process.env.XDG_CACHE_HOME = path.join(tmp, 'cache');
    const far = path.join('cache', 'cstar', 'packages', 'far', 'c'.repeat(40));
    fs.mkdirSync(path.join(tmp, far), { recursive: true });
    for (const f of ['__init__.cst', 'm.cst']) fs.writeFileSync(path.join(tmp, far, f), 'tag():\n    return 1\n');
    fs.writeFileSync(path.join(app, 'cstar.lock'), 'version = 1\r\n' +
      [['aaa', 'a'], ['far', 'c'], ['other', 'b']].map(([n, c]) =>
        `\r\n[[package]]\r\nname = "${n}"\r\ncommit = "${c.repeat(40)}"\r\n`).join(''));
    check('an installed git package is found by its commit in cstar.lock',
      finds('far', path.join(far, '__init__.cst')) && finds('far.m', path.join(far, 'm.cst')));
    check('a package that only cstar.lock names is not found', finds('other', null));
    if (savedCache === undefined) delete process.env.XDG_CACHE_HOME;
    else process.env.XDG_CACHE_HOME = savedCache;
    check('an object property is no package', finds('constructor', null));
    fs.writeFileSync(path.join(src, 'ports.cst'), 'tag():\n    return 1\n');
    check('a local file wins over a package', finds('ports', 'app/src/ports.cst'));

    process.env.PENTEST_PATH = path.join(tmp, 'old');
    check('$PENTEST_PATH is not searched', T.resolveModule('viaenv', tmp) === null);
  } finally {
    if (savedPentestPath === undefined) delete process.env.PENTEST_PATH;
    else process.env.PENTEST_PATH = savedPentestPath;
    fs.rmSync(tmp, { recursive: true, force: true });
  }

  // No user-visible "Pentest" left in hover/completion texts.
  check('hover/completion texts do not say "not available in Pentest"',
    extSrc.indexOf('not available in Pentest') === -1);
  check('code fences use the cstar language tag',
    extSrc.indexOf('```pentest') === -1 && extSrc.indexOf('```cstar') !== -1);
}

// ===========================================================================
section('the editor on Windows: Run per shell, CLI discovery, CSTAR_PATH separator (10-02)');
{
  const tryRequire = (p) => {
    try { return require(path.join(EXT_ROOT, 'src', p)); } catch (e) { return null; }
  };
  const S = tryRequire('shell.js');
  const C = tryRequire('cli.js');
  check('src/shell.js loads without vscode', !!S && typeof S.shellKind === 'function' &&
    typeof S.runCommand === 'function');
  check('src/cli.js loads without vscode', !!C && typeof C.cliLocations === 'function' &&
    typeof C.isExplicitPath === 'function');
  const sk = S ? S.shellKind : () => null;
  const rc = S ? S.runCommand : () => null;

  // Which shell the terminal runs.
  check('pwsh.exe is PowerShell', sk('C:\\Program Files\\PowerShell\\7\\pwsh.exe', 'win32') === 'pwsh');
  check('powershell.exe is PowerShell',
    sk('C:\\WINDOWS\\System32\\WindowsPowerShell\\v1.0\\powershell.exe', 'win32') === 'pwsh');
  check('cmd.exe is cmd', sk('C:\\WINDOWS\\System32\\cmd.exe', 'win32') === 'cmd');
  check('Git Bash is POSIX', sk('C:\\Program Files\\Git\\bin\\bash.exe', 'win32') === 'posix');
  check('/bin/zsh is POSIX', sk('/bin/zsh', 'linux') === 'posix');
  check('pwsh on Linux is PowerShell', sk('/usr/bin/pwsh', 'linux') === 'pwsh');
  check('unknown shell on Windows defaults to PowerShell', sk('', 'win32') === 'pwsh' &&
    sk(undefined, 'win32') === 'pwsh');
  check('unknown shell on Linux defaults to POSIX', sk('', 'linux') === 'posix');

  // The command for each shell.
  const wcli = 'C:\\Users\\a b\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe';
  const wfile = "C:\\tmp\\it's a test & co\\hello.cst";
  check('PowerShell: call operator, single quotes, quote doubled',
    rc('pwsh', wcli, wfile) ===
      "& 'C:\\Users\\a b\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe' run " +
      "'C:\\tmp\\it''s a test & co\\hello.cst'");
  check('PowerShell: $ stays literal (single quotes)',
    rc('pwsh', 'cstar', 'C:\\$x\\y.cst') === "& 'cstar' run 'C:\\$x\\y.cst'");
  check('cmd: double quotes, backslashes kept as they are',
    rc('cmd', wcli, wfile) ===
      '"C:\\Users\\a b\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe" run ' +
      '"C:\\tmp\\it\'s a test & co\\hello.cst"');
  check('POSIX: the Linux command for a plain path is unchanged',
    rc('posix', 'cstar', '/home/u/proj/x.cst') === '"cstar" run "/home/u/proj/x.cst"');
  check('POSIX: $, `, " and \\ are escaped inside double quotes',
    rc('posix', '/opt/cstar', '/p/a$b`c"d\\e.cst') ===
      '"/opt/cstar" run "/p/a\\$b\\`c\\"d\\\\e.cst"');

  // Explicit paths in cstar.executable.
  const iep = C ? C.isExplicitPath : () => null;
  check('C:\\tools\\cstar.exe is an explicit path', iep('C:\\tools\\cstar.exe') === true);
  check('/opt/cstar/bin/cstar is an explicit path', iep('/opt/cstar/bin/cstar') === true);
  check('tools\\cstar.exe (relative, backslash) is an explicit path', iep('tools\\cstar.exe') === true);
  check('cstar is a name, not a path', iep('cstar') === false);

  // Candidate list per platform.
  const cl = C ? C.cliLocations : () => [];
  const linux = cl('cstar', { platform: 'linux', env: {}, homedir: '/home/u' });
  check('Linux candidates unchanged: PATH name, ~/.local/bin, the developer checkout',
    JSON.stringify(linux) === JSON.stringify(['cstar', '/home/u/.local/bin/cstar',
      '/home/u/Projects/Pentest/build/cstar']));
  const wenv = { LOCALAPPDATA: 'C:\\Users\\u\\AppData\\Local' };
  const wdef = cl('cstar', { platform: 'win32', env: wenv, homedir: 'C:\\Users\\u',
    readInstallDir: () => null });
  check('Windows: PATH name first, then the setup\'s default folder',
    wdef[0] === 'cstar' &&
    wdef.indexOf('C:\\Users\\u\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe') === 1);
  check('Windows: no ~/.local/bin candidate', wdef.every((c) => c.indexOf('.local') === -1));
  const wcus = cl('cstar', { platform: 'win32', env: wenv, homedir: 'C:\\Users\\u',
    readInstallDir: () => 'D:\\Tools\\cstar' });
  check('Windows: the folder the setup recorded comes before the default one',
    wcus[1] === 'D:\\Tools\\cstar\\bin\\cstar.exe' &&
    wcus[2] === 'C:\\Users\\u\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe');
  const wsame = cl('cstar', { platform: 'win32', env: wenv, homedir: 'C:\\Users\\u',
    readInstallDir: () => 'C:\\Users\\u\\AppData\\Local\\Programs\\cstar' });
  check('Windows: duplicate candidates removed',
    wsame.length === new Set(wsame.map((c) => c.toLowerCase())).size);
  let threw = false;
  let wfail = [];
  try {
    wfail = cl('cstar', { platform: 'win32', env: wenv, homedir: 'C:\\Users\\u',
      readInstallDir: () => { throw new Error('reg failed'); } });
  } catch (e) { threw = true; }
  check('Windows: a registry failure is skipped, not an error',
    !threw && wfail[0] === 'cstar' && wfail.length >= 2);
  const wnoenv = cl('cstar', { platform: 'win32', env: {}, homedir: 'C:\\Users\\u',
    readInstallDir: () => null });
  check('Windows: no LOCALAPPDATA falls back to <home>\\AppData\\Local',
    wnoenv.indexOf('C:\\Users\\u\\AppData\\Local\\Programs\\cstar\\bin\\cstar.exe') !== -1);
  const wother = cl('mycstar', { platform: 'win32', env: wenv, homedir: 'C:\\Users\\u',
    readInstallDir: () => 'D:\\Tools\\cstar' });
  check('Windows: a non-default name is only looked up on PATH',
    JSON.stringify(wother) === JSON.stringify(['mycstar']));

  // The registry is read through `reg export` (UTF-16), not `reg query`,
  // whose OEM code page output turns a non-ASCII folder into U+FFFD.
  const pie = C && C.parseInstallDirExport ? C.parseInstallDirExport : () => undefined;
  const regFile = (body) => '\uFEFFWindows Registry Editor Version 5.00\r\n\r\n' +
    '[HKEY_CURRENT_USER\\Software\\cstar]\r\n' + body + '\r\n\r\n';
  check('registry export: a non-ASCII install folder is read exactly',
    pie(regFile('"InstallDir"="C:\\\\Users\\\\Jos\u00e9\\\\cstar test \u00e9"')) ===
      'C:\\Users\\Jos\u00e9\\cstar test \u00e9');
  check('registry export: escaped quotes and other values are handled',
    pie(regFile('"Version"="0.4.0"\r\n"InstallDir"="D:\\\\a \\"b\\""')) === 'D:\\a "b"');
  check('registry export: a value under another key is not taken',
    pie('[HKEY_CURRENT_USER\\Software\\cstar\\sub]\r\n"InstallDir"="X:\\\\no"\r\n') === null);
  check('registry export: no value, or an empty file, is null',
    pie(regFile('"Version"="0.4.0"')) === null && pie('') === null);
  check('the extension does not read the registry with `reg query`',
    fs.readFileSync(path.join(__dirname, '..', 'src', 'cli.js'), 'utf8').indexOf("'query'") === -1);

  // The extension uses them.
  check('extension builds Run for vscode.env.shell with shellKind/runCommand',
    extSrc.indexOf('vscode.env.shell') !== -1 && extSrc.indexOf('runCommandFor(runShell()') !== -1 &&
    extSrc.indexOf('runCommand(shellKind(') !== -1);
  check('extension treats cstar.executable with isExplicitPath', extSrc.indexOf('isExplicitPath(') !== -1 &&
    extSrc.indexOf("includes('/')") === -1);
  check('CSTAR_PATH uses path.delimiter (no ":" join/split left)',
    extSrc.indexOf("CSTAR_PATH).split(':')") === -1 && extSrc.indexOf(".join(':')") === -1 &&
    extSrc.indexOf('path.delimiter') !== -1);

  // Run end to end through the fake terminal: PowerShell on Windows.
  if (S && typeof ext._test.runCommandFor === 'function') {
    check('extension Run command for a Windows PowerShell terminal',
      ext._test.runCommandFor('C:\\WINDOWS\\System32\\WindowsPowerShell\\v1.0\\powershell.exe', 'win32',
        'cstar', 'C:\\p\\x.cst') === "& 'cstar' run 'C:\\p\\x.cst'");
  } else {
    check('extension exposes runCommandFor on _test', false);
  }
}

section('0.5: native interop declarations — cfunc / cinclude (SPEC §4.5, §15.3)');
{
  // Contextual, not reserved: the source keeps them out of RESERVED.
  check('extension source keeps cfunc/cinclude/extern out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'(cfunc|cinclude|extern)'/.test(extSrc));
  // Grammar: the cfunc header and the cinclude line.
  const cb = grammar.repository['cfunc-block'];
  check('grammar has a cfunc-block rule embedding source.c',
    !!cb && cb.contentName === 'meta.embedded.block.c' &&
    cb.patterns.some((p) => p.include === 'source.c'));
  check('cfunc-block ends at the first non-blank line not deeper than the header',
    !!cb && cb.end === '^(?!\\1[ \\t]+\\S)(?=[ \\t]*\\S)');
  const t = tokenize('cfunc hyp(a: float, b: f32) -> float:');
  check('`cfunc hyp(…)`: cfunc is keyword.other',
    hasScope(t.find((k) => k.t === 'cfunc'), 'keyword.other.cstar'));
  check('`cfunc hyp(…)`: hyp is the function name',
    hasScope(t.find((k) => k.t === 'hyp'), 'entity.name.function.cstar'));
  check('`cfunc hyp(…)`: the parameter list is scoped',
    t.some((k) => hasScope(k, 'meta.function.parameters.cstar')));
  const ci = tokenize('cinclude "<math.h>"');
  check('`cinclude "<math.h>"`: cinclude is keyword.other',
    hasScope(ci.find((k) => k.t === 'cinclude'), 'keyword.other.cstar'));
  check('`cinclude "<math.h>"`: the header is a string',
    ci.some((k) => hasScope(k, 'string.quoted.double.cstar')));
  for (const line of ['cfunc = 3', 'x = cfunc(1)', 'cinclude = "x"', 'print(cinclude)']) {
    check(`\`${line}\`: an ordinary name, not keyword.other`,
      !tokenize(line).some((k) => (k.t === 'cfunc' || k.t === 'cinclude') &&
        hasScope(k, 'keyword.other.cstar')));
  }
  // Snippets.
  check('snippet cfunc declares a typed C function',
    !!snippets.cfunc && /^cfunc \$\{1:name\}\(/.test(snippets.cfunc.body[0]));
  check('snippet cinclude', !!snippets.cinclude && /^cinclude "</.test(snippets.cinclude.body[0]));
  // Completion: both offered as contextual keyword items, once.
  const items = completions('cfunc = 1\ncinclude = 2\n', 0);
  const cf = items.filter((i) => labelOf(i) === 'cfunc');
  check('completion: cfunc offered once, as a keyword', cf.length === 1 &&
    cf[0].kind === fakeVscode.CompletionItemKind.Keyword);
  check('completion: cfunc documented (C body, SPEC §15.3)', cf.length === 1 &&
    /C function/.test(docText(cf[0])) && /§15\.3/.test(docText(cf[0])));
  const ci2 = items.filter((i) => labelOf(i) === 'cinclude');
  check('completion: cinclude offered once, as a keyword', ci2.length === 1 &&
    ci2[0].kind === fakeVscode.CompletionItemKind.Keyword);
  // A cfunc is a document function; its C body declares nothing.
  const src = 'cfunc add(a: int, b: int) -> int:\n    switch (a) {\n    default:\n        return a + b;\n    }\n\nprint(add(1, 2))\n';
  const items2 = completions(src, src.length);
  const add = findItem(items2, 'add');
  check('completion: cfunc name offered as a function', !!add &&
    add.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: a C label in the body is not a declaration', !findItem(items2, 'default') ||
    findItem(items2, 'default').kind !== fakeVscode.CompletionItemKind.Function);
  check('completion: the word cfunc is not offered as a function',
    !items2.some((i) => labelOf(i) === 'cfunc' && i.kind === fakeVscode.CompletionItemKind.Function));
  // Hover: the declaration words, and a cfunc's signature at a use.
  check('hover cfunc in its declaration shape: the C function doc',
    /C function/.test(hoverText(hover(src, 1))));
  check('hover cinclude in its declaration shape',
    /#include/.test(hoverText(hover('cinclude "<math.h>"\n', 2))));
  const cfDoc = hoverText(hover(src, 1));
  const ciDoc = hoverText(hover('cinclude "<math.h>"\n', 2));
  check('hover cfunc: text and bytes types with <name>_len, and cstar_raise',
    /`text`/.test(cfDoc) && /<name>_len/.test(cfDoc) &&
    /cstar_raise/.test(cfDoc) && !/Coming in 0\.5: `text`/.test(cfDoc));
  check('hover cfunc: the brace check is mentioned',
    /unbalanced/.test(cfDoc));
  check('hover cinclude: local headers and the run cache',
    /local header/.test(ciDoc) && /run-cache key/.test(ciDoc) &&
    !/coming in 0\.5/.test(ciDoc));
  check('hover bare cfunc variable: not the declaration doc',
    !/C function/.test(hoverText(hover('cfunc = 1\n', 1))));
  const at = src.indexOf('add(1') + 1;
  check('hover a cfunc call: shows the cfunc signature',
    /cfunc add\(a: int, b: int\) -> int:/.test(hoverText(hover(src, at))));
}

section('0.5: extern blocks and ptr (SPEC §15.2, §15.4)');
{
  // Grammar: the header like the cfunc header; declaration lines inside.
  const xb = grammar.repository['extern-block'];
  check('grammar has an extern-block rule, included at the top level',
    !!xb && grammar.patterns.some((p) => p.include === '#extern-block'));
  check('extern-block ends at the first non-blank line not deeper than the header',
    !!xb && xb.end === '^(?!\\1[ \\t]+\\S)(?=[ \\t]*\\S)');
  const xt = tokenize('extern "m", "lib/x.dll":');
  check('`extern "m", …:`: extern is keyword.other',
    hasScope(xt.find((k) => k.t === 'extern'), 'keyword.other.cstar'));
  check('`extern "m", …:`: the library names are strings',
    xt.filter((k) => hasScope(k, 'string.quoted.double.cstar')).length === 2);
  const decl = xb && xb.patterns.find((p) => p.name === 'meta.function.native.cstar');
  const dm = decl && new RegExp(decl.match).exec('    abs(n: i32) -> i32 as c_abs');
  check('extern declaration line: the C name, the typed parameters, `as` and the alias',
    !!dm && dm[2] === 'abs' && dm[3] === '(n: i32) -> i32' && dm[4] === 'as' && dm[5] === 'c_abs' &&
    decl.captures['2'].name === 'entity.name.function.cstar' &&
    decl.captures['3'].patterns.some((p) => p.include === '#ctype-header') &&
    decl.captures['4'].name === 'keyword.other.cstar' &&
    decl.captures['5'].name === 'entity.name.function.cstar');
  const dm2 = decl && new RegExp(decl.match).exec('    cst_noop()');
  check('extern declaration line without a result or alias', !!dm2 && dm2[2] === 'cst_noop' &&
    dm2[5] === undefined);
  const ct = grammar.repository['ctype-header'].patterns.find((p) => p.name === 'storage.type.c-type.cstar');
  check('ctype-header highlights ptr', !!ct && new RegExp(ct.match).test('ptr') &&
    !new RegExp(ct.match).test('ptrx'));
  for (const line of ['extern = 3', 'x = extern(1)', 'print(extern)', 'extern.x = 1']) {
    check(`\`${line}\`: an ordinary name, not keyword.other`,
      !tokenize(line).some((k) => k.t === 'extern' && hasScope(k, 'keyword.other.cstar')));
  }
  // Snippet.
  check('snippet extern declares a library block with one declaration',
    !!snippets.extern && /^extern "\$\{1:m\}":$/.test(snippets.extern.body[0]) &&
    /^\t\$\{2:cos\}\(/.test(snippets.extern.body[1]));
  // Completion: offered once as a keyword; declarations are functions.
  const src = 'extern "c", "lib/x.dll":\n    strlen(s: text) -> usize\n' +
    '    abs(n: i32) -> i32 as c_abs  // the C abs\n\n    free(p: ptr)\n' +
    'extern "m":\n    cos(x: float) -> float\n    fmod(x: float, y: float) -> float as fmodulo\n' +
    '\nprint(c_abs(-1), cos(0.0), fmodulo(5.0, 2.0))\n';
  const items = completions(src, src.length);
  const ex = items.filter((i) => labelOf(i) === 'extern');
  check('completion: extern offered once, as a keyword', ex.length === 1 &&
    ex[0].kind === fakeVscode.CompletionItemKind.Keyword);
  check('completion: extern documented (library names, OSError, SPEC §15.4)', ex.length === 1 &&
    /shared library/.test(docText(ex[0])) && /OSError/.test(docText(ex[0])) &&
    /§15\.4/.test(docText(ex[0])));
  check('completion: the word extern is not offered as a function',
    !items.some((i) => labelOf(i) === 'extern' && i.kind === fakeVscode.CompletionItemKind.Function));
  for (const nm of ['strlen', 'c_abs', 'free', 'cos', 'fmodulo']) {
    const it = findItem(items, nm);
    check(`completion: extern declaration ${nm} offered as a function`, !!it &&
      it.kind === fakeVscode.CompletionItemKind.Function);
  }
  check('completion: an aliased C name is not a function (fmod is the alias fmodulo)',
    !items.some((i) => labelOf(i) === 'fmod' && i.kind === fakeVscode.CompletionItemKind.Function));
  // Hover: the declaration word, and a declaration's line at a use.
  const xDoc = hoverText(hover(src, 1));
  check('hover extern in its declaration shape: library names, lazy load, UB',
    /shared library/.test(xDoc) && /`\.so`/.test(xDoc) && /`\.dll`/.test(xDoc) &&
    /first call/.test(xDoc) && /variadic/.test(xDoc));
  check('hover bare extern variable: not the declaration doc',
    !/shared library/.test(hoverText(hover('extern = 1\n', 1))));
  const at = src.indexOf('c_abs(-1)') + 1;
  check('hover an extern call: shows the declaration line',
    /abs\(n: i32\) -> i32 as c_abs/.test(hoverText(hover(src, at))) &&
    !/the C abs/.test(hoverText(hover(src, at))));
  // ptr: no longer "coming", documented in cfunc and getattr.
  check('extension source no longer says ptr is coming in 0.5',
    !/Coming in 0\.5: `ptr`/.test(extSrc));
  const cfDoc = hoverText(hover('cfunc f(p: ptr) -> ptr:\n    return p;\n', 1));
  check('hover cfunc: ptr is an available C type', /`ptr`/.test(cfDoc) &&
    /`buffer` \(pointer plus a hidden `<name>_len`/.test(cfDoc));
  check('getattr doc names ptr .address', /`ptr` `\.address`/.test(extSrc));
}

// ===========================================================================
section('0.5: buffer (shadowable builtins and methods, SPEC §15.5)');
{
  check('extension source no longer says anything is coming in 0.5',
    !/Coming in 0\.5/.test(extSrc));
  for (const name of ['buffer', 'buffer_from']) {
    const t = tokenize(`b = ${name}(x)`);
    const tok = t.find((k) => k.t === name);
    check(`grammar: ${name}(...) scoped as builtin`, !!tok
      && hasScope(tok, 'support.function.cstar'));
    check(`grammar: bare ${name} not builtin`, !ruleMatches('builtin', name));
  }
  const items = completions('x = 1', 5);
  for (const name of ['buffer', 'buffer_from']) {
    const it = findItem(items, name);
    check(`completion: ${name} offered as builtin Function`, !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check(`completion: ${name} marked shadowable, not reserved`, !!it
      && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
    check(`completion: ${name} doc cites SPEC §15.5`, !!it && /§15\.5/.test(docText(it)));
  }
  check('extension source keeps buffer/buffer_from out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'(buffer|buffer_from)'/.test(extSrc));
  const src = 'size(buffer):\n    return buffer\nbuffer_from = 1\n';
  const own = completions(src, src.length);
  for (const w of ['buffer', 'buffer_from'])
    check(`completion: user binding ${w} offered as a variable`, !!own.find((i) =>
      labelOf(i) === w && i.kind === fakeVscode.CompletionItemKind.Variable));
  const t = hoverText(hover('b = buffer(16)\n', 5));
  check('hover buffer(...): builtin contract', /zero bytes/.test(t) && /§15\.5/.test(t));
  check('hover buffer parameter: not the builtin',
    !/§15\.5/.test(hoverText(hover('size(buffer):\n', 7))));
  const m = completions('b.', 2);
  const rd = m.find((i) => labelOf(i) === 'read_u32_be');
  check('method read_u32_be: a buffer method, big-endian', !!rd
    && /buffer/.test(rd.detail) && /big-endian/.test(docText(rd)));
  const wr = m.find((i) => labelOf(i) === 'write_u64');
  check('method write_u64: names the range error', !!wr
    && /out of range for u64/.test(docText(wr)));
  check('no _be variants for one-byte types',
    !m.find((i) => labelOf(i) === 'read_u8_be' || labelOf(i) === 'write_i8_be'));
  const xDoc = hoverText(hover('extern "c":\n    f(p: buffer, n: usize)\n', 1));
  check('hover extern: bytes and buffer are single pointers',
    /`bytes` and `buffer`\s+are a single pointer/.test(xDoc));
}

// ===========================================================================
section('0.6: json_text (JSON output, SPEC §5.11.11)');
{
  const tok = tokenize('s = json_text(v, 2)').find((k) => k.t === 'json_text');
  check('grammar: json_text(...) scoped as builtin', !!tok
    && hasScope(tok, 'support.function.cstar'));
  check('grammar: bare json_text not builtin', !ruleMatches('builtin', 'json_text'));
  const it = findItem(completions('x = 1', 5), 'json_text');
  check('completion: json_text offered as builtin Function', !!it
    && it.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: json_text marked shadowable, not reserved', !!it
    && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
  check('completion: json_text doc cites SPEC §5.11.11 and its errors', !!it
    && /§5\.11\.11/.test(docText(it)) && /not JSON serializable/.test(docText(it))
    && /Circular reference detected/.test(docText(it)));
  check('extension source keeps json_text out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'json_text'/.test(extSrc));
  const src = 'f(json_text):\n    return json_text\n';
  check('completion: user binding json_text offered as a variable',
    !!completions(src, src.length).find((i) =>
      labelOf(i) === 'json_text' && i.kind === fakeVscode.CompletionItemKind.Variable));
  const t = hoverText(hover('s = json_text(v)\n', 5));
  check('hover json_text(...): builtin contract', /json\.dumps/.test(t) && /§5\.11\.11/.test(t));
  check('hover json_text parameter: not the builtin',
    !/§5\.11\.11/.test(hoverText(hover('f(json_text):\n', 3))));
}

// ===========================================================================
section('0.6: json_parse (JSON input, SPEC §5.11.11)');
{
  const tok = tokenize('v = json_parse(t)').find((k) => k.t === 'json_parse');
  check('grammar: json_parse(...) scoped as builtin', !!tok
    && hasScope(tok, 'support.function.cstar'));
  check('grammar: bare json_parse not builtin', !ruleMatches('builtin', 'json_parse'));
  const it = findItem(completions('x = 1', 5), 'json_parse');
  check('completion: json_parse offered as builtin Function', !!it
    && it.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: json_parse marked shadowable, not reserved', !!it
    && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
  check('completion: json_parse doc cites SPEC §5.11.11 and its errors', !!it
    && /§5\.11\.11/.test(docText(it)) && /json\.loads/.test(docText(it))
    && /line 3 column 7 \(char 25\)/.test(docText(it))
    && /integer out of range/.test(docText(it)));
  check('extension source keeps json_parse out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'json_parse'/.test(extSrc));
  const src = 'f(json_parse):\n    return json_parse\n';
  check('completion: user binding json_parse offered as a variable',
    !!completions(src, src.length).find((i) =>
      labelOf(i) === 'json_parse' && i.kind === fakeVscode.CompletionItemKind.Variable));
  const t = hoverText(hover('v = json_parse(t)\n', 5));
  check('hover json_parse(...): builtin contract', /json\.loads/.test(t) && /§5\.11\.11/.test(t));
  check('hover json_parse parameter: not the builtin',
    !/§5\.11\.11/.test(hoverText(hover('f(json_parse):\n', 3))));
}

// ===========================================================================
section('0.5: proc_open (another process\'s memory, SPEC §15.6)');
{
  const tok = tokenize('p = proc_open(pid)').find((k) => k.t === 'proc_open');
  check('grammar: proc_open(...) scoped as builtin', !!tok
    && hasScope(tok, 'support.function.cstar'));
  check('grammar: bare proc_open not builtin', !ruleMatches('builtin', 'proc_open'));
  const it = findItem(completions('x = 1', 5), 'proc_open');
  check('completion: proc_open offered as builtin Function', !!it
    && it.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: proc_open marked shadowable, not reserved', !!it
    && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
  check('completion: proc_open doc cites SPEC §15.6 and its errors', !!it
    && /§15\.6/.test(docText(it)) && /permission denied for process/.test(docText(it)));
  check('extension source keeps proc_open out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'proc_open'/.test(extSrc));
  const src = 'f(proc_open):\n    return proc_open\n';
  check('completion: user binding proc_open offered as a variable',
    !!completions(src, src.length).find((i) =>
      labelOf(i) === 'proc_open' && i.kind === fakeVscode.CompletionItemKind.Variable));
  const t = hoverText(hover('p = proc_open(4)\n', 5));
  check('hover proc_open(...): builtin contract', /all-or-nothing/.test(t) && /§15\.6/.test(t));
  check('hover proc_open parameter: not the builtin',
    !/§15\.6/.test(hoverText(hover('f(proc_open):\n', 3))));
  const m = completions('p.', 2);
  const rd = m.find((i) => labelOf(i) === 'read');
  check('method read: documented for buffer and process', !!rd
    && /buffer/.test(rd.detail) && /process/.test(rd.detail)
    && /in process <pid>/.test(docText(rd)));
  const wr = m.find((i) => labelOf(i) === 'write');
  check('method write: the process form is all or nothing', !!wr
    && /cannot write <n> bytes/.test(docText(wr)));
  const cl = m.find((i) => labelOf(i) === 'close');
  check('method close: a process method, closing twice allowed', !!cl
    && /process/.test(cl.detail) && /again does nothing/.test(docText(cl)));
}

// ===========================================================================
section('0.6: tcp_connect, tcp_listen (TCP sockets, SPEC §5.11.12)');
{
  for (const name of ['tcp_connect', 'tcp_listen']) {
    const tok = tokenize('s = ' + name + '(h, p)').find((k) => k.t === name);
    check('grammar: ' + name + '(...) scoped as builtin', !!tok
      && hasScope(tok, 'support.function.cstar'));
    check('grammar: bare ' + name + ' not builtin', !ruleMatches('builtin', name));
    const it = findItem(completions('x = 1', 5), name);
    check('completion: ' + name + ' offered as builtin Function', !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check('completion: ' + name + ' marked shadowable, not reserved', !!it
      && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
    check('completion: ' + name + ' doc cites SPEC §5.11.12 and OSError', !!it
      && /§5\.11\.12/.test(docText(it)) && /OSError/.test(docText(it)));
    check('extension source keeps ' + name + ' out of RESERVED',
      !new RegExp("RESERVED = new Set\\(\\[[^\\]]*'" + name + "'").test(extSrc));
    const src = 'f(' + name + '):\n    return ' + name + '\n';
    check('completion: user binding ' + name + ' offered as a variable',
      !!completions(src, src.length).find((i) =>
        labelOf(i) === name && i.kind === fakeVscode.CompletionItemKind.Variable));
    check('hover ' + name + ' parameter: not the builtin',
      !/§5\.11\.12/.test(hoverText(hover('f(' + name + '):\n', 3))));
  }
  const it = findItem(completions('x = 1', 5), 'tcp_connect');
  check('completion: tcp_connect doc names its socket methods and an error text', !!it
    && /recv\(n\)/.test(docText(it)) && /connection refused/.test(docText(it)));
  const t = hoverText(hover('l = tcp_listen("", 0)\n', 5));
  check('hover tcp_listen(...): builtin contract', /accept\(\)/.test(t) && /§5\.11\.12/.test(t));
  const m = completions('s.', 2);
  for (const [meth, type] of [['send', 'socket'], ['recv', 'socket'], ['shutdown', 'socket'],
                              ['accept', 'listener'], ['set_timeout', 'listener']]) {
    const mi = m.find((i) => labelOf(i) === meth);
    check('method ' + meth + ': documented for ' + type, !!mi && new RegExp(type).test(mi.detail));
  }
  const cl = m.find((i) => labelOf(i) === 'close');
  check('method close: also a socket and listener method', !!cl
    && /socket/.test(cl.detail) && /listener/.test(cl.detail) && /closed socket/.test(docText(cl)));
  const rv = m.find((i) => labelOf(i) === 'recv');
  check('method recv: end of stream and timeout documented', !!rv
    && /b""/.test(docText(rv)) && /recv\(\) timed out/.test(docText(rv)));
}

section('0.6: after, every, run_loop, stop_loop (event loop, SPEC §5.11.13)');
{
  for (const name of ['after', 'every', 'run_loop', 'stop_loop']) {
    const tok = tokenize('t = ' + name + '(a, b)').find((k) => k.t === name);
    check('grammar: ' + name + '(...) scoped as builtin', !!tok
      && hasScope(tok, 'support.function.cstar'));
    check('grammar: bare ' + name + ' not builtin', !ruleMatches('builtin', name));
    const it = findItem(completions('x = 1', 5), name);
    check('completion: ' + name + ' offered as builtin Function', !!it
      && it.kind === fakeVscode.CompletionItemKind.Function);
    check('completion: ' + name + ' marked shadowable, not reserved', !!it
      && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
    check('completion: ' + name + ' doc cites SPEC §5.11.13', !!it
      && /§5\.11\.13/.test(docText(it)));
    check('extension source keeps ' + name + ' out of RESERVED',
      !new RegExp("RESERVED = new Set\\(\\[[^\\]]*'" + name + "'").test(extSrc));
    const src = 'f(' + name + '):\n    return ' + name + '\n';
    check('completion: user binding ' + name + ' offered as a variable',
      !!completions(src, src.length).find((i) =>
        labelOf(i) === name && i.kind === fakeVscode.CompletionItemKind.Variable));
    check('hover ' + name + ' parameter: not the builtin',
      !/§5\.11\.13/.test(hoverText(hover('f(' + name + '):\n', 3))));
  }
  const af = findItem(completions('x = 1', 5), 'after');
  check('completion: after doc names the timer and an error text', !!af
    && /cancel\(\)/.test(docText(af)) && /must not be negative/.test(docText(af)));
  const t = hoverText(hover('run_loop()\n', 2));
  check('hover run_loop(): builtin contract', /stop_loop/.test(t) && /§5\.11\.13/.test(t));
  const m = completions('s.', 2);
  for (const [meth, type] of [['on_data', 'socket'], ['on_error', 'socket'], ['end', 'socket'],
                              ['write', 'socket'], ['on_accept', 'listener'], ['cancel', 'timer']]) {
    const mi = m.find((i) => labelOf(i) === meth);
    check('method ' + meth + ': documented for ' + type, !!mi && new RegExp(type).test(mi.detail));
  }
  const od = m.find((i) => labelOf(i) === 'on_data');
  check('method on_data: end of stream and the watched recv() error documented', !!od
    && /b""/.test(docText(od)) && /recv\(\) on a socket watched by the loop/.test(docText(od)));
}

section('0.6: http_app (HTTP server, SPEC §5.11.14)');
{
  const tok = tokenize('app = http_app()').find((k) => k.t === 'http_app');
  check('grammar: http_app(...) scoped as builtin', !!tok && hasScope(tok, 'support.function.cstar'));
  check('grammar: bare http_app not builtin', !ruleMatches('builtin', 'http_app'));
  const it = findItem(completions('x = 1', 5), 'http_app');
  check('completion: http_app offered as builtin Function', !!it
    && it.kind === fakeVscode.CompletionItemKind.Function);
  check('completion: http_app marked shadowable, not reserved', !!it
    && /shadowable/.test(it.detail) && !/reserved/.test(it.detail));
  check('completion: http_app doc cites SPEC §5.11.14 and the return rules', !!it
    && /§5\.11\.14/.test(docText(it)) && /404/.test(docText(it)) && /204/.test(docText(it)));
  check('extension source keeps http_app out of RESERVED',
    !/RESERVED = new Set\(\[[^\]]*'http_app'/.test(extSrc));
  const src = 'f(http_app):\n    return http_app\n';
  check('completion: user binding http_app offered as a variable',
    !!completions(src, src.length).find((i) =>
      labelOf(i) === 'http_app' && i.kind === fakeVscode.CompletionItemKind.Variable));
  const t = hoverText(hover('app = http_app()\n', 8));
  check('hover http_app(): builtin contract', /route/.test(t) && /§5\.11\.14/.test(t));
  const m = completions('s.', 2);
  for (const [meth, type] of [['route', 'app'], ['listen', 'app'], ['static', 'app'], ['close', 'app'],
                              ['json', 'request'], ['text', 'request']]) {
    const mi = m.find((i) => labelOf(i) === meth);
    check('method ' + meth + ': documented for ' + type, !!mi && new RegExp(type).test(mi.detail));
  }
  const rt = m.find((i) => labelOf(i) === 'route');
  check('method route: parameters and the duplicate error documented', !!rt
    && /<path:name>/.test(docText(rt)) && /already defined/.test(docText(rt)));
  const st = m.find((i) => labelOf(i) === 'static');
  check('method static: index.html, 304 and the duplicate error documented', !!st
    && /index\.html/.test(docText(st)) && /304/.test(docText(st)) && /already mounted/.test(docText(st)));
}

// ===========================================================================
// Report
// ===========================================================================

function finish() {
  sections.forEach((s, i) => {
    const end = i + 1 < sections.length ? sections[i + 1].at : total;
    const count = end - s.at;
    process.stdout.write(`  ${String(count).padStart(4)}  ${s.name}\n`);
  });

  process.stdout.write('\n');
  if (failures.length) {
    process.stdout.write('FAILURES:\n');
    for (const f of failures) process.stdout.write('  ✗ ' + f + '\n');
    process.stdout.write('\n');
  }
  process.stdout.write(
    `TOTAL: ${total} checks — ${total - failed} passed, ${failed} failed\n`
  );
  process.exit(failed ? 1 : 0);
}

// The dirty-run scenario resolves asynchronously (await doc.save()); every
// other check above has run synchronously by now.
if (late) late.then(finish, finish);
else finish();
