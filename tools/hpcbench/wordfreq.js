// scoreboard: wordfreq — the Node.js variant of wordfreq.cst: the same text from the same Lehmer LCG
// (700 000 words from a 2 000-word vocabulary in lower, Title or UPPER case, 12 to a line), split into
// lines and words, lower-cased and counted in a Map, ranked by count (most first), ties by word. One
// untimed warm-up run, then REPS timed runs. Plain idiomatic JavaScript: String split/toLowerCase, a Map,
// one Array sort with a two-key comparator (Array.prototype.sort is stable).
// Output contract: line 1 = checksum over the top 100 (sum of rank x (count x 1000003 + a hash of the
// word)), line 2 = kernel seconds.
'use strict';

const V = 2000;
const N_WORDS = 700000;
const PER_LINE = 12;
const REPS = 5;
const ALPHA = 'abcdefghijklmnopqrstuvwxyz';

let x = 12345;

// the vocabulary: V words of 3 to 10 letters, each in three spellings
const lowerV = [];
const titleV = [];
const upperV = [];
for (let i = 0; i < V; i++) {
  x = (x * 48271) % 2147483647;
  const n = 3 + (x % 8);
  const letters = [];
  for (let j = 0; j < n; j++) {
    x = (x * 48271) % 2147483647;
    letters.push(ALPHA[x % 26]);
  }
  const w = letters.join('');
  lowerV.push(w);
  titleV.push(w[0].toUpperCase() + w.slice(1));
  upperV.push(w.toUpperCase());
}

// the text: the smaller of two draws picks the word, a third draw its spelling
const lines = [];
let words = [];
for (let i = 0; i < N_WORDS; i++) {
  x = (x * 48271) % 2147483647;
  const a = x % V;
  x = (x * 48271) % 2147483647;
  const b = x % V;
  x = (x * 48271) % 2147483647;
  const k = Math.min(a, b);
  const s = x % 3;
  if (s === 0) words.push(lowerV[k]);
  else if (s === 1) words.push(titleV[k]);
  else words.push(upperV[k]);
  if (words.length === PER_LINE) {
    lines.push(words.join(' '));
    words = [];
  }
}
if (words.length > 0) lines.push(words.join(' '));
const text = lines.join('\n');

function countWords(text) {
  const counts = new Map();
  for (const line of text.split('\n')) {
    for (const w of line.split(' ')) {
      const k = w.toLowerCase();
      counts.set(k, (counts.get(k) ?? 0) + 1);
    }
  }
  return [...counts].sort((p, q) => q[1] - p[1] || (p[0] < q[0] ? -1 : p[0] > q[0] ? 1 : 0));
}

let ranked = countWords(text); // warm-up: one untimed run

const t0 = process.hrtime.bigint();
for (let r = 0; r < REPS; r++) ranked = countWords(text);
const t1 = process.hrtime.bigint();

let total = 0;
for (let i = 0; i < 100; i++) {
  const [word, count] = ranked[i];
  let h = 0;
  for (let j = 0; j < word.length; j++) h = (h * 31 + word.charCodeAt(j)) % 1000003;
  total += (i + 1) * (count * 1000003 + h);
}
console.log(total);
console.log(Number(t1 - t0) / 1e9);
