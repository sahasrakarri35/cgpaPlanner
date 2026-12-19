// The page: editing, saving in this browser, and showing what engine.js works out.
(function () {
  "use strict";
  const $ = (id) => document.getElementById(id);
  const KEY = "cgpa-planner";
  const NAMES = [...CGPA.GRADES].reverse().map((g) => g[0]);

  const row = (code, title, credits, grade, locked) => ({ code, title, credits, grade, locked });
  // Same data as examples/sample_transcript.json.
  const sample = () => ({ semesters: [
    { name: "Sem 1", subjects: [row("MA101", "Calculus", 4, "A"), row("PH101", "Physics", 3, "B+"), row("CS101", "Programming", 4, "O"), row("HS101", "English", 1.5, "F")] },
    { name: "Sem 2", subjects: [row("MA102", "Linear Algebra", 4, "A+"), row("CS102", "OOP", 4, "B"), row("EE101", "Circuits", 3, "C"), row("HS101", "English", 1.5, "B")] },
    { name: "Sem 3", subjects: [row("CS201", "DSA", 4, "A"), row("CS202", "DBMS", 3.5, "B+"), row("MA201", "Probability", 4, "P"), row("CS203", "DSA Lab", 1.5, "O")] },
    { name: "Sem 4", subjects: [row("CS301", "Operating Systems", 4), row("CS302", "Networks", 3), row("CS303", "Networks Lab", 1.5, undefined, "A+")] },
  ] });
  const blank = () => ({ semesters: [{ name: "Sem 1", subjects: [row("", "", 4)] }] });

  let state = { transcript: sample(), target: 7.5, sample: true };
  try {
    const saved = JSON.parse(localStorage.getItem(KEY));
    if (saved) state = { transcript: read(saved.transcript), target: saved.target, sample: saved.sample === true };
  } catch { /* unreadable or blocked storage: start from the sample */ }

  function store() {
    try { localStorage.setItem(KEY, JSON.stringify(state)); } catch { /* private mode: nothing to save to */ }
  }

  // Turns any parsed JSON into a transcript, or throws with a message for the user.
  function read(doc) {
    if (!doc || !Array.isArray(doc.semesters)) throw new Error("This isn't a CGPA Planner file.");
    const text = (v) => (typeof v === "string" ? v : "");
    const grade = (v) => {
      if (v === undefined || v === null || v === "") return undefined;
      const g = CGPA.normalize(v);
      if (!NAMES.includes(g)) throw new Error("The file has a grade that isn't on the CBCS scale: " + String(v));
      return g;
    };
    return { semesters: doc.semesters.map((s) => {
      if (!s || !Array.isArray(s.subjects)) throw new Error("A semester in this file has no list of subjects.");
      return { name: text(s.name), subjects: s.subjects.map((x) => {
        if (!x || typeof x !== "object") throw new Error("A subject in this file can't be read.");
        const g = grade(x.grade);
        return row(text(x.code), text(x.title), typeof x.credits === "number" ? x.credits : null, g, g ? undefined : grade(x.locked));
      }) };
    }) };
  }

  function el(tag, props, ...children) {
    const e = Object.assign(document.createElement(tag), props);
    e.append(...children);
    return e;
  }
  function select(label, options, value, onChange) {
    const s = el("select", { ariaLabel: label }, ...options.map(([v, text]) => el("option", { value: v, textContent: text })));
    s.value = value || "";
    s.onchange = () => onChange(s.value || undefined);
    return s;
  }
  function edited() { state.sample = false; update(); }

  let cells = []; // cells[semester] = { name, sgpa, subjects: [{ code, credits, plan, problem }] }

  function render() {
    cells = [];
    $("semesters").replaceChildren(...state.transcript.semesters.map(renderSemester));
    update();
  }

  function renderSemester(sem, i) {
    const name = el("input", { value: sem.name, ariaLabel: "Semester name", oninput: () => { sem.name = name.value; edited(); } });
    const c = { name, sgpa: el("span", { className: "sgpa" }), subjects: [] };
    cells.push(c);
    const remove = el("button", { className: "del", textContent: "\u00d7", title: "Remove semester", ariaLabel: "Remove " + (sem.name || "semester"), onclick: () => {
      if (sem.subjects.length && !confirm("Remove " + (sem.name || "this semester") + " and its subjects?")) return;
      state.transcript.semesters.splice(i, 1); state.sample = false; render();
    } });
    const add = el("button", { className: "add", textContent: "Add subject", onclick: () => {
      sem.subjects.push(row("", "", 4)); state.sample = false; render();
      cells[i].subjects.at(-1).code.focus();
    } });
    return el("div", { className: "semester" },
      el("div", { className: "sem-head" }, name, c.sgpa, remove),
      el("div", { className: "cols", ariaHidden: "true" }, ...["Code", "Subject", "Credits", "Grade"].map((t) => el("span", { textContent: t }))),
      ...sem.subjects.map((x, j) => renderSubject(sem, x, j, c)), add);
  }

  function renderSubject(sem, x, j, c) {
    const code = el("input", { className: "code", value: x.code, ariaLabel: "Course code", oninput: () => { x.code = code.value; edited(); } });
    const title = el("input", { value: x.title, ariaLabel: "Subject name", oninput: () => { x.title = title.value; edited(); } });
    const credits = el("input", { className: "credits", type: "number", min: "0.25", max: "100", step: "0.25", value: x.credits === null ? "" : x.credits, ariaLabel: "Credits",
      oninput: () => { x.credits = credits.value === "" ? null : Number(credits.value); edited(); } });
    const grade = select("Grade", [["", "Not yet"], ...NAMES.map((g) => [g, g])], x.grade, (g) => { x.grade = g; if (g) x.locked = undefined; edited(); });
    grade.className = "grade";
    const plan = el("div", { className: "plan" });
    const problem = el("div", { className: "problem" });
    const remove = el("button", { className: "del", textContent: "\u00d7", title: "Remove subject", ariaLabel: "Remove " + (x.code || "subject"),
      onclick: () => { sem.subjects.splice(j, 1); state.sample = false; render(); } });
    c.subjects.push({ code, credits, plan, problem });
    return el("div", { className: "row" }, code, title, credits, grade, plan, remove, problem);
  }

  // Recomputes everything without rebuilding the fields, so typing keeps its focus.
  function update() {
    store();
    const t = state.transcript;
    const errors = CGPA.validate(t);
    const report = errors.length ? null : CGPA.report(t);
    const result = errors.length ? null : CGPA.solve(t, state.target);
    const best = report && CGPA.bestAttempts(t);
    const aims = new Map(result ? result.suggested.map((s) => [s.code, s.grade]) : []);

    $("note").hidden = !state.sample;
    if (state.sample) $("note-text").textContent = "These are sample grades, so you can see how it works.";

    t.semesters.forEach((sem, i) => {
      const c = cells[i];
      c.name.setAttribute("aria-invalid", errors.some((e) => e.sem === i && e.field === "name"));
      c.sgpa.textContent = "SGPA " + CGPA.format(report ? report.semesters[i].sgpa : null);
      sem.subjects.forEach((x, j) => {
        const cell = c.subjects[j];
        const mine = errors.filter((e) => e.sem === i && e.sub === j);
        for (const f of ["code", "credits"]) cell[f].setAttribute("aria-invalid", mine.some((e) => e.field === f));
        cell.problem.textContent = mine.map((e) => e.message).join(" ");
        showPlan(cell, x, aims.get(CGPA.normalize(x.code)), result, best);
      });
    });
    showPlanner(errors, report, result);
  }

  function showPlan(cell, x, aim, result, best) {
    if (x.grade) {
      const replaced = best && best.get(CGPA.normalize(x.code)).subject !== x;
      cell.plan.replaceChildren(...(replaced ? [el("span", { className: "soft", textContent: "Better attempt counts" })] : []));
      return;
    }
    let choice = cell.plan.querySelector("select");
    if (!choice) {
      choice = select("Plan", [["", "Suggest a grade"], ...NAMES.map((g) => [g, "I'll get " + g])], x.locked, (g) => { x.locked = g; edited(); });
      cell.plan.replaceChildren(choice);
    }
    const old = cell.plan.querySelector(".aim");
    if (old) old.remove();
    if (!x.locked && aim) {
      const any = result.verdict === "Already met";
      cell.plan.append(el("span", { className: "aim", textContent: any ? "Any grade" : "Aim for " + aim, title: any ? "Any grade reaches the target" : "Aim for " + aim }));
    }
  }

  function showPlanner(errors, report, r) {
    $("cgpa").textContent = CGPA.format(report ? report.cgpa : null);
    $("credits").textContent = report ? report.credits.earned + " credits earned" : "";
    const say = (tone, verdict, detail, numbers) => {
      $("verdict").className = "verdict " + tone;
      $("verdict").textContent = verdict;
      $("detail").textContent = detail;
      $("numbers").replaceChildren(...numbers.flatMap(([k, v]) => [el("dt", { textContent: k }), el("dd", { textContent: v })]));
    };
    if (errors.length) {
      const empty = errors[0].sem === null;
      return say(empty ? "" : "bad", empty ? errors[0].message : "Fix the highlighted fields", empty ? "" : "Your CGPA will appear once they're fixed.", []);
    }
    if (!r) return say("bad", "Enter a target from 0 to 10", "Use at most 2 decimals.", []);

    const T = CGPA.format(state.target);
    const lowest = CGPA.formatBound(r.min_cgpa, state.target, r.verdict !== "Already met");
    const highest = CGPA.formatBound(r.max_cgpa, state.target, r.verdict === "Impossible");
    const open = r.free_credits;
    const numbers = [["Lowest possible CGPA", lowest], ["Highest possible CGPA", highest]];
    if (!open) {
      const met = r.verdict === "Already met";
      return say(met ? "good" : "bad", met ? T + " is reached" : T + " is out of reach", "No subjects are left to plan. Mark a subject \"Not yet\" to plan it.", []);
    }
    const average = "You need an average of " + CGPA.format(r.required_average) + " over the " + open + " credits left to plan.";
    if (r.verdict === "Already met") say("good", T + " is already safe", "Any grades in the subjects left will keep you there.", numbers);
    else if (r.verdict === "Impossible") say("bad", T + " is out of reach", "Even O in everything left gives " + highest + ".", numbers);
    else {
      numbers.unshift(["CGPA with these grades", CGPA.format(r.projected_cgpa)]);
      if (r.verdict === "Stretch") say("warn", T + " is a stretch", average, numbers);
      else say("good", "You can reach " + T, average, numbers);
    }
  }

  function setTarget(v, from) {
    state.target = v;
    if (from !== "input") $("target").value = v === null ? "" : v.toFixed(2);
    if (from !== "slider" && v !== null) $("slider").value = v;
    update();
  }
  function replace(next) { state.transcript = next; state.sample = false; render(); }
  const mayDiscard = () => state.sample || confirm("This replaces the grades you've entered. Continue?");

  $("target").oninput = () => setTarget($("target").value === "" ? null : Number($("target").value), "input");
  $("slider").oninput = () => setTarget(Number($("slider").value), "slider");
  $("own").onclick = () => { replace(blank()); cells[0].subjects[0].code.focus(); };
  $("clear").onclick = () => { if (mayDiscard()) replace(blank()); };
  $("add-semester").onclick = () => {
    state.transcript.semesters.push({ name: "Sem " + (state.transcript.semesters.length + 1), subjects: [row("", "", 4)] });
    state.sample = false; render();
    cells.at(-1).subjects[0].code.focus();
  };
  $("save").onclick = () => {
    const url = URL.createObjectURL(new Blob([JSON.stringify(state.transcript, null, 2) + "\n"], { type: "application/json" }));
    el("a", { href: url, download: "my-grades.json" }).click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  };
  $("open").onclick = () => $("file").click();
  $("file").onchange = async () => {
    const f = $("file").files[0];
    $("file").value = "";
    if (!f) return;
    try {
      let doc;
      try { doc = JSON.parse(await f.text()); } catch { throw new Error("This file isn't valid JSON."); }
      const next = read(doc);
      if (mayDiscard()) replace(next);
    } catch (e) { alert(e.message); }
  };

  render();
  setTarget(typeof state.target === "number" ? state.target : null);
})();
