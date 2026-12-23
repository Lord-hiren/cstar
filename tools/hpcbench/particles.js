// scoreboard: particles — the Node.js twin of particles.cst (same objects,
// same visits, same checksum).
class Particle {
  constructor(x, y, vx, vy) {
    this.x = x;
    this.y = y;
    this.vx = vx;
    this.vy = vy;
    this.steps = 0;
  }

  step(dt) {
    this.x = this.x + this.vx * dt;
    this.y = this.y + this.vy * dt;
    this.steps = this.steps + 1;
  }
}

function buildAll(n) {
  const out = [];
  let r = 12345;
  for (let i = 0; i < n; i++) {
    r = (r * 48271) % 2147483647;
    out.push(new Particle((r % 1000) * 0.5, (r % 777) * 0.25, (r % 13) - 6.5, (r % 11) - 5.5));
  }
  return out;
}

function runPass(ps, dt) {
  let e = 0.0;
  for (const p of ps) {
    p.step(dt);
    e = e + (p.vx * p.vx + p.vy * p.vy) * 0.5 + p.x * 0.001 - p.y * 0.002 + p.steps;
  }
  return e;
}

const ps = buildAll(200000);
runPass(ps, 0.01);
let e = 0.0;
const t0 = process.hrtime.bigint();
for (let r = 0; r < 20; r++) e += runPass(ps, 0.01);
const t1 = process.hrtime.bigint();
console.log(Math.trunc(e * 1000.0));
console.log(Number(t1 - t0) / 1e9);
