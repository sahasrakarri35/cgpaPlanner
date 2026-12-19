// The calculator behind the web page: the same rules as the C++ code in src/.
// tests/web/parity_test.js checks both give the same answers. No DOM access here.
(function (root) {
  "use strict";

  const GRADES = [["F", 0], ["P", 4], ["C", 5], ["B", 6], ["B+", 7], ["A", 8], ["A+", 9], ["O", 10]];
  const POINTS = new Map(GRADES);
  const MAX_POINTS = 10;
  const MAX_CREDITS = 100;

  const normalize = (s) => String(s == null ? "" : s).trim().toUpperCase();
  const gradePoints = (g) => POINTS.get(normalize(g));
  const has = (v) => v !== undefined && v !== null && v !== "";

  // Whole quarter-credits, or null unless > 0 and a multiple of 0.25.
  function quarterCredits(credits) {
    const q = Math.round(credits * 4);
    return typeof credits === "number" && isFinite(credits) && q > 0 && Math.abs(credits * 4 - q) < 1e-9 ? q : null;
  }

  // Every problem, as {sem, sub, field, message}; sem and sub are indices or null.
  function validate(t) {
    const errors = [];
    const add = (sem, sub, field, message) => errors.push({ sem, sub, field, message });
    if (!t.semesters.some((s) => s.subjects.length)) {
      add(null, null, null, "Add a subject to get started.");
      return errors;
    }
    const open = new Set();
    t.semesters.forEach((s, i) => {
      if (!normalize(s.name)) add(i, null, "name", "Give the semester a name.");
      s.subjects.forEach((x, j) => {
        const code = normalize(x.code);
        if (!code) add(i, j, "code", "Enter a course code.");
        if (quarterCredits(x.credits) === null) add(i, j, "credits", "Credits must be above 0, in steps of 0.25.");
        else if (x.credits > MAX_CREDITS) add(i, j, "credits", "Credits can be at most 100.");
        if (has(x.grade) && gradePoints(x.grade) === undefined) add(i, j, "grade", "Unknown grade.");
        if (has(x.locked) && (has(x.grade) || gradePoints(x.locked) === undefined)) add(i, j, "locked", "Unknown or misplaced locked grade.");
        if (!has(x.grade) && code) {
          if (open.has(code)) add(i, j, "code", code + " is already listed without a grade.");
          open.add(code);
        }
      });
    });
    return errors;
  }

  // Highest graded attempt per course; ties go to the later attempt.
  function bestAttempts(t) {
    const best = new Map();
    for (const s of t.semesters) for (const x of s.subjects) {
      if (!has(x.grade)) continue;
      const a = { cq: quarterCredits(x.credits), points: gradePoints(x.grade), subject: x };
      const old = best.get(normalize(x.code));
      if (!old || a.points >= old.points) best.set(normalize(x.code), a);
    }
    return best;
  }

  function average(attempts) {
    let total = 0, cq = 0;
    for (const a of attempts) { total += a.cq * a.points; cq += a.cq; }
    return cq ? total / cq : null;
  }

  // Assumes validate() found nothing.
  function report(t) {
    const best = [...bestAttempts(t).values()];
    const sum = (list) => list.reduce((n, a) => n + a.cq, 0) / 4;
    const graded = (s) => s.subjects.filter((x) => has(x.grade))
      .map((x) => ({ cq: quarterCredits(x.credits), points: gradePoints(x.grade) }));
    return {
      semesters: t.semesters.map((s) => ({
        name: s.name, sgpa: average(graded(s)), credits: s.subjects.reduce((n, x) => n + x.credits, 0),
      })),
      cgpa: average(best),
      credits: {
        attempted: sum(t.semesters.flatMap(graded)), earned: sum(best.filter((a) => a.points > 0)), gpa: sum(best),
      },
    };
  }

  // reach[i] is a bit set (as a BigInt) of the totals subjects i.. can add with values in [lo, hi].
  function reachability(free, lo, hi) {
    const reach = new Array(free.length + 1).fill(0n);
    reach[free.length] = 1n;
    for (let i = free.length - 1; i >= 0; i--) {
      for (const c of free[i].choices) {
        if (c.eff >= lo && c.eff <= hi) reach[i] |= reach[i + 1] << BigInt(free[i].cq * c.eff);
      }
    }
    return reach;
  }
  const test = (bits, i) => i >= 0 && ((bits >> BigInt(i)) & 1n) === 1n;

  // Least total >= need, then the most even grades, then the lowest grades in subject order.
  function chooseGrades(free, need) {
    const maxTotal = free.reduce((n, f) => n + f.cq * MAX_POINTS, 0);
    const any = reachability(free, 0, MAX_POINTS)[0];
    let target = need;
    while (target <= maxTotal && !test(any, target)) target++;
    for (let spread = 0; spread <= MAX_POINTS; spread++) {
      let best = null;
      for (let lo = 0; lo + spread <= MAX_POINTS; lo++) {
        const reach = reachability(free, lo, lo + spread);
        if (!test(reach[0], target)) continue;
        let left = target;
        const picks = free.map((f, i) => {
          const c = f.choices.find((o) => o.eff >= lo && o.eff <= lo + spread && test(reach[i + 1], left - f.cq * o.eff));
          left -= f.cq * c.eff;
          return c;
        });
        const differs = best && picks.findIndex((c, i) => c.eff !== best[i].eff);
        if (!best || (differs >= 0 && picks[differs].eff < best[differs].eff)) best = picks;
      }
      if (best) return best;
    }
    return [];
  }

  // target: 0-10 with at most 2 decimals. Assumes validate() found nothing.
  // Returns null for an invalid target.
  function solve(t, target) {
    if (typeof target !== "number") return null;
    const t100 = Math.round(target * 100);
    if (!(target >= 0 && target <= 10) || Math.abs(target * 100 - t100) >= 1e-6) return null;
    const fixed = bestAttempts(t);
    let C = 0, P = 0;
    const free = [];
    for (const s of t.semesters) for (const x of s.subjects) {
      if (has(x.grade)) continue;
      const code = normalize(x.code), cq = quarterCredits(x.credits);
      const floor = fixed.has(code) ? fixed.get(code).points : 0;
      fixed.delete(code);
      C += cq;
      if (has(x.locked)) P += cq * Math.max(floor, gradePoints(x.locked));
      else free.push({
        code, cq, floor,
        choices: [{ eff: floor, grade: "F" }, ...GRADES.filter((g) => g[1] > floor).map((g) => ({ eff: g[1], grade: g[0] }))],
      });
    }
    for (const a of fixed.values()) { C += a.cq; P += a.cq * a.points; }

    const freeCq = free.reduce((n, f) => n + f.cq, 0);
    const min = P + free.reduce((n, f) => n + f.cq * f.floor, 0);
    const max = P + freeCq * MAX_POINTS;
    const gap = t100 * C - 100 * P;
    const r = {
      verdict: "Impossible", required_average: freeCq ? Math.max(gap, 0) / (100 * freeCq) : null,
      min_cgpa: min / C, max_cgpa: max / C, suggested: [], projected_cgpa: null, free_credits: freeCq / 4,
    };
    if (100 * min >= t100 * C) {
      r.verdict = "Already met";
      r.suggested = free.map((f) => ({ code: f.code, grade: "F" }));
      r.projected_cgpa = r.min_cgpa;
    } else if (100 * max >= t100 * C) {
      r.verdict = gap >= 900 * freeCq ? "Stretch" : "Achievable";
      const picks = chooseGrades(free, Math.ceil(gap / 100));
      r.suggested = free.map((f, i) => ({ code: f.code, grade: picks[i].grade }));
      r.projected_cgpa = (P + free.reduce((n, f, i) => n + f.cq * picks[i].eff, 0)) / C;
    }
    return r;
  }

  const format = (v) => (v === null ? "\u2013" : (Math.floor(v * 100 + 0.5 + 1e-9) / 100).toFixed(2));
  // For a bound that misses the target: never round up to look equal to it.
  function formatBound(v, target, misses) {
    const text = format(v);
    return misses && text === format(target) ? (Math.floor(v * 100 + 1e-9) / 100).toFixed(2) : text;
  }

  const api = { GRADES, normalize, validate, bestAttempts, report, solve, format, formatBound };
  if (typeof module !== "undefined" && module.exports) module.exports = api;
  else root.CGPA = api;
})(typeof window !== "undefined" ? window : globalThis);
