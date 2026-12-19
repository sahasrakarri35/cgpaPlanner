// Checks web/engine.js against the C++ program on random transcripts.
// Usage: node parity_test.js <path to cgpa executable>
"use strict";
const { execFileSync } = require("child_process");
const fs = require("fs");
const os = require("os");
const path = require("path");
const engine = require("../../web/engine.js");

const exe = process.argv[2];
const dir = fs.mkdtempSync(path.join(os.tmpdir(), "cgpa-"));
const file = path.join(dir, "t.json");
let seed = 42;
const pick = (n) => (seed = (seed * 48271) % 2147483647) % n;
const credits = [0.25, 0.5, 1, 1.5, 3, 3.5, 4, 4.5, 12];
const grade = () => engine.GRADES[pick(8)][0];

function transcript() {
  const semesters = [];
  let id = 0;
  for (let s = 0, n = 1 + pick(3); s < n; s++) {
    const subjects = [];
    for (let i = pick(6); i > 0; i--) {
      const x = { code: "G" + (pick(4) ? id++ : pick(id + 1)), title: "t", credits: credits[pick(9)], grade: grade() };
      subjects.push(x);
    }
    semesters.push({ name: "S" + s, subjects });
  }
  const open = [];
  for (let i = 0, n = pick(9); i < n; i++) {
    const code = pick(4) ? "R" + i : "g" + pick(id + 1);
    if (open.some((x) => x.code === code)) continue;
    const x = { code, title: "t", credits: credits[pick(9)] };
    if (pick(5) === 0) x.locked = grade();
    open.push(x);
  }
  semesters.push({ name: "Next", subjects: open });
  if (!semesters.some((s) => s.subjects.length)) open.push({ code: "R", title: "t", credits: 3 });
  return { semesters };
}

const near = (a, b) => (a === null || b === null ? a === b : Math.abs(a - b) < 1e-9);
const seen = {};
let failures = 0;
for (let i = 0; i < 300; i++) {
  const t = transcript();
  const target = pick(1001) / 100;
  fs.writeFileSync(file, JSON.stringify(t));
  const run = (...args) => JSON.parse(execFileSync(exe, [args[0], file, ...args.slice(1), "--json"], { encoding: "utf8" }));
  const want = run("predict", "--target", String(target));
  const wantReport = run("report");
  const got = engine.solve(t, target);
  const gotReport = engine.report(t);
  seen[want.verdict] = (seen[want.verdict] || 0) + 1;
  const ok = engine.validate(t).length === 0 && got.verdict === want.verdict &&
    ["required_average", "min_cgpa", "max_cgpa", "projected_cgpa"].every((k) => near(got[k], want[k])) &&
    JSON.stringify(got.suggested) === JSON.stringify(want.suggested) &&
    near(gotReport.cgpa, wantReport.cgpa) &&
    gotReport.semesters.every((s, j) => near(s.sgpa, wantReport.semesters[j].sgpa)) &&
    ["attempted", "earned", "gpa"].every((k) => near(gotReport.credits[k], wantReport.credits[k]));
  if (!ok && failures++ < 3) console.error("MISMATCH", target, JSON.stringify(t), "\nC++", want, "\nJS ", got);
}
fs.rmSync(dir, { recursive: true });
console.log(`300 transcripts, ${failures} mismatches`, seen);
process.exit(failures || Object.keys(seen).length < 4 ? 1 : 0);
