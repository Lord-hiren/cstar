// scoreboard: records — the Node.js twin of records.cst (same records, same
// visits, same checksum).
class Account {
  constructor(number, owner, balance, rate, visits) {
    this.number = number;
    this.owner = owner;
    this.balance = balance;
    this.rate = rate;
    this.visits = visits;
  }

  fee() {
    return this.rate * 3 + this.visits;
  }
}

function buildAll(n) {
  const out = [];
  let x = 12345;
  for (let i = 0; i < n; i++) {
    x = (x * 48271) % 2147483647;
    out.push(new Account(i, x % 1000, x % 10007, x % 7, 0));
  }
  return out;
}

function runPass(accounts) {
  let s = 0;
  for (const a of accounts) {
    a.visits = a.visits + 1;
    s = s + a.balance * a.rate + a.owner - (a.number % 3) + a.fee();
  }
  return s;
}

const accounts = buildAll(200000);
runPass(accounts);
let s = 0;
const t0 = process.hrtime.bigint();
for (let r = 0; r < 20; r++) s += runPass(accounts);
const t1 = process.hrtime.bigint();
console.log(s);
console.log(Number(t1 - t0) / 1e9);
