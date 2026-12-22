// scoreboard: ptrlist — the Node.js variant of ptrlist.cst and ptrlist.c: a linked list of 1M class
// instances chained in the same Fisher-Yates-shuffled order (the same Lehmer LCG sequence), one uncounted
// warm-up pass, then 6 timed passes summing the node values. Plain idiomatic JavaScript: a class whose
// constructor sets both fields.
// Output contract: line 1 = checksum (sum of node values x reps), line 2 = kernel seconds.
'use strict';

class Node {
  constructor(val) {
    this.val = val;
    this.nxt = null;
  }
}

const n = 1000000;
const reps = 6;

const nodes = [];
for (let i = 0; i < n; i++) nodes.push(new Node(i));

// Fisher-Yates shuffle driven by a Lehmer LCG, the sequence ptrlist.cst and ptrlist.c run
const a = [];
for (let i = 0; i < n; i++) a.push(i);
let x = 12345;
for (let i = n - 1; i > 0; i--) {
  x = (x * 48271) % 2147483647;
  const j = x % (i + 1);
  const t = a[i];
  a[i] = a[j];
  a[j] = t;
}

for (let k = 0; k < n - 1; k++) nodes[a[k]].nxt = nodes[a[k + 1]];
nodes[a[n - 1]].nxt = null;
const head = nodes[a[0]];

// warm-up: one uncounted pass over the chain
let warm = 0;
for (let cur = head; cur !== null; cur = cur.nxt) warm += cur.val;

let s = 0;
const t0 = process.hrtime.bigint();
for (let r = 0; r < reps; r++) {
  for (let cur = head; cur !== null; cur = cur.nxt) s += cur.val;
}
const t1 = process.hrtime.bigint();
console.log(s);
console.log(Number(t1 - t0) / 1e9);
