/* PhiSave · Phigros 存档工坊 —— 前端 */
(() => {
  "use strict";

  const $ = (s, el = document) => el.querySelector(s);
  const $$ = (s, el = document) => [...el.querySelectorAll(s)];
  const esc = (s) =>
    String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const fmt = (n, d = 0) => Number(n ?? 0).toLocaleString("zh-CN", { minimumFractionDigits: d, maximumFractionDigits: d });

  const DIFFS = ["EZ", "HD", "IN", "AT", "Legacy"];
  const ACTIVE_DIFFS = ["EZ", "HD", "IN", "AT"];
  const DIFF_LABEL = { EZ: "EZ", HD: "HD", IN: "IN", AT: "AT", Legacy: "Legacy" };
  const MONEY_UNITS = ["KB", "MB", "GB", "TB", "PB"];

  const CH8 = [
    ["CraveWave.LandRoot", "Crave Wave"],
    ["TheChariotREVIIVAL.Attoclef", "The Chariot ~REVIIVAL~"],
    ["Retribution.nmyKryexe", "Retribution"],
    ["Luminescence.米虾Fomiki初云CLoudie", "Luminescence"],
    ["DistortedFate.Sakuzyo", "Distorted Fate"],
    ["DESTRUCTION321.Normal1zervsBrokenNerdz", "DESTRUCTION 3,2,1"],
  ];
  const CH9 = [
    ["Implexrough.Silentroommommy", "Implexrough"],
    ["AboutTheUniverse.SOTUIMIssionary", "About The Universe"],
    ["Evanescent.LeaF", "Evanescent"],
    ["ExoplanetaryMirage.かめりあ", "Exoplanetary Mirage"],
    ["EntrancetotheChaos.打打だいずvssiromaru", "Entrance to the Chaos"],
    ["TrueHomeTrueWorldRework.816ThreeNumbers", "True Home, True World"],
  ];
  const CH9P2 = [
    ["Ametrine.GRYSCLMIssionary", "Ametrine"],
    ["Petrichor.voidMournfinale", "Petrichor"],
    ["ハテ.rNFrums", "ハテ"],
    ["DesultorySignals.technoplanet", "Desultory Signals"],
    ["Message.くるぶっこちゃん", "Message"],
    ["WhatdoyouwantmorethanaHappyending.Apo11oHALOprogramft安月名莉子大瀬良あい", "What do you want…"],
  ];
  const KEY_TYPE_LABELS = ["收藏品阅读", "单曲解锁", "收藏品", "曲绘", "头像"];
  const SONG_RECORD_KEY = [
    "倒霉蛋", "船", "Shadow", "心之所向", "inferior", "DESTRUCTION 3,2,1", "Distorted Fate", "Cuvism",
  ];
  const LIFE_TIERS = [1, 10, 50, 100, 200];
  const STEP_LABEL = ["第二部分入场", "等待 True Home (Rework)", "Ametrine 已解锁", "Petrichor 已解锁", "已到达最终挑战"];

  const state = {
    token: "",
    sid: null,
    filename: "",
    size: 0,
    save: null,
    songs: [],
    songMap: new Map(),
    chapters: [],
    chEx: false,
    view: "overview",
    dirty: false,
    cloud: null,
    profile: null,
    warnings: [],
    rec: { q: "", diff: "IN", only: false, sort: "index", sel: new Set(), bs: "", ba: "" },
    keys: { q: "", limit: 80 },
    jsonDraft: null,
    diff: null,
    diffLoading: false,
    meta: null,
    // 移动端壳（Android / iOS）的 WebView 不支持文件选择与下载，
    // 由 /api/config 的 mobile 字段置为 true，界面改成云存档优先。
    mobile: false,
  };

  /* 撤销 / 重做
     每次用户手势（click / change）开始前抓一份存档快照，touch() 时如果状态
     确实变了就压栈。这样不用在每个 handler 里手动记录。 */
  const undoStack = [];
  const redoStack = [];
  const UNDO_LIMIT = 40;
  let gestureBefore = null;
  let lastCommitAt = 0;

  function beginGesture() {
    if (state.save) gestureBefore = JSON.stringify(state.save);
  }

  function commitGesture() {
    if (!gestureBefore) return;
    const after = JSON.stringify(state.save);
    if (after === gestureBefore) { gestureBefore = null; return; }

    // 拖动滑块会连续触发 change，400ms 内的连续改动合并成一步
    const now = Date.now();
    if (!(now - lastCommitAt < 400 && undoStack.length)) {
      undoStack.push(gestureBefore);
      if (undoStack.length > UNDO_LIMIT) undoStack.shift();
    }
    redoStack.length = 0;
    lastCommitAt = now;
    gestureBefore = null;
  }

  function afterHistoryJump() {
    state.dirty = true;
    state.diff = null;
    state.rec.sel.clear();
    gestureBefore = null;
    render(false);
  }

  function undo() {
    if (!undoStack.length) return toast("没有可撤销的操作");
    redoStack.push(JSON.stringify(state.save));
    state.save = JSON.parse(undoStack.pop());
    afterHistoryJump();
    toast("已撤销", "ok");
  }

  function redo() {
    if (!redoStack.length) return toast("没有可重做的操作");
    undoStack.push(JSON.stringify(state.save));
    state.save = JSON.parse(redoStack.pop());
    afterHistoryJump();
    toast("已重做", "ok");
  }

  /* ------------------------------------------------------------------ */
  /* 工具                                                                */
  /* ------------------------------------------------------------------ */

  const norm = (id) => (id.endsWith(".0") ? id.slice(0, -2) : id);
  const songInfo = (id) => state.songMap.get(norm(id));
  const songName = (id) => songInfo(id)?.name || norm(id);
  const songConst = (id, diff) => {
    const s = songInfo(id);
    return s ? s[diff] ?? null : null;
  };

  /* 成绩页的每一行代表“一首歌”，而不只是存档里已有的记录：
     曲库里的歌即使存档里还没成绩也会列出来（标成未游玩，可点「添加」），
     存档里有、曲库里查不到的未知曲目也保留。行用曲名归一化后的 key 标识，
     这样新添加的记录不会让勾选状态丢失。 */
  const recKeyOf = (name) => "n:" + norm(name);

  function allRows() {
    const recs = state.save.gameRecord.records;
    const recByName = new Map();
    recs.forEach((r, i) => {
      const k = recKeyOf(r.name);
      if (!recByName.has(k)) recByName.set(k, []);
      recByName.get(k).push({ r, i });
    });
    const rows = [];
    for (const s of state.songs) {
      const k = recKeyOf(s.id);
      const hits = recByName.get(k) || [];
      if (!hits.length) {
        rows.push({ key: k, r: null, i: -1, name: s.id });
        continue;
      }
      hits.forEach((h, n) => rows.push({ key: n ? `${k}#${h.i}` : k, r: h.r, i: h.i, name: h.r.name }));
    }
    recs.forEach((r, i) => {
      const k = recKeyOf(r.name);
      const first = recByName.get(k)[0].i;
      if (first === i && !songInfo(r.name)) rows.push({ key: k, r, i, name: r.name });
      else if (first !== i) rows.push({ key: `${k}#${i}`, r, i, name: r.name });
    });
    return rows;
  }

  function findRow(key) {
    return allRows().find((row) => row.key === key) || null;
  }

  /** 给还没有记录的曲目补一条记录（只改内存里的存档结构，导出时才写回）。 */
  function ensureRecord(row) {
    if (row.r) {
      row.r.levels = row.r.levels || {};
      return row.r;
    }
    const rec = { name: row.name + ".0", unlock: 0, fc: 0, levels: {}, _extra: "" };
    const recs = state.save.gameRecord.records;
    recs.push(rec);
    row.r = rec;
    row.i = recs.length - 1;
    return rec;
  }

  // 当前难度是否存在：曲库里有该难度定数，或者存档里已经有这条成绩；
  // 曲库里查不到的未知曲目（比如新歌）保留，避免被筛没。
  const rowHasDiff = (row, diff) => {
    const s = songInfo(row.name);
    if (!s) return true;
    return s[diff] != null || !!row.r?.levels?.[diff];
  };

  function getPath(obj, path) {
    return path.split(".").reduce((o, k) => (o == null ? o : o[k]), obj);
  }
  function setPath(obj, path, val) {
    const parts = path.split(".");
    let cur = obj;
    for (let i = 0; i < parts.length - 1; i++) cur = cur[parts[i]];
    cur[parts[parts.length - 1]] = val;
  }

  function bitsOf(v, n) {
    return Array.from({ length: n }, (_, i) => (v >> i) & 1);
  }
  function packBits(arr) {
    return arr.reduce((a, b, i) => a | ((b ? 1 : 0) << i), 0);
  }
  function popcount(v) {
    let n = 0;
    while (v) { n += v & 1; v >>= 1; }
    return n;
  }

  function songRks(acc, c) {
    if (c == null || acc < 70) return 0;
    const r = (acc - 55) / 45;
    return c * r * r;
  }

  function computeRks() {
    const recs = state.save?.gameRecord?.records || [];
    const vals = [];
    let phi = 0;
    for (const r of recs) {
      for (const d of ACTIVE_DIFFS) {
        const lv = r.levels?.[d];
        if (!lv) continue;
        const c = songConst(r.name, d);
        if (c == null) continue;
        const v = songRks(lv.acc, c);
        vals.push(v);
        if (lv.acc >= 100) phi = Math.max(phi, v);
      }
    }
    vals.sort((a, b) => b - a);
    const top = vals.slice(0, 19).reduce((a, b) => a + b, 0);
    return (phi + top) / 20;
  }

  function computeStats() {
    const recs = state.save?.gameRecord?.records || [];
    let charts = 0, phi = 0, fc = 0;
    for (const r of recs) {
      for (let i = 0; i < ACTIVE_DIFFS.length; i++) {
        const lv = r.levels?.[ACTIVE_DIFFS[i]];
        if (!lv) continue;
        charts++;
        if (lv.acc >= 100) phi++;
        if ((r.fc >> i) & 1) fc++;
      }
    }
    return { charts, phi, fc };
  }

  /* ---------------- 一致性检查 ---------------- */

  function checkIssues() {
    const p = P();
    const out = [];
    const add = (text) => out.push({ text });

    if (p._version >= 3) {
      if (p.chapter8UnlockSecondPhase && !p.chapter8UnlockBegin)
        add("第八章：已进入第二阶段，但入场未解锁");
      if (p.chapter8Passed && !p.chapter8UnlockSecondPhase)
        add("第八章：已通关，但第二阶段未解锁");

      const ch9Active = !!(p.chapter9UnlockBegin || p.chapter9SongUnlocked || p.chapter9Phase2Begin ||
        p.chapter9Phase2SongUnlocked || p.chapter9Phase2Step || p.chapter9Phase2Passed || p.c9BaselineChallengeReached);
      if (ch9Active && !p.chapter8Passed)
        add("第九章存在进度，但第八章尚未通关（游戏内可能不识别）");

      if (p._version >= 5 && !p.chapter9UnlockBegin) {
        if (p.chapter9SongUnlocked) add("第九章：未入场却已有曲目解锁");
        if (p.chapter9Phase2Begin || p.chapter9Phase2SongUnlocked || p.chapter9Phase2Step)
          add("第九章里层：未入场却已有进度");
      }
      if ((p.chapter9SecretChallengeLifeTier || 0) > 4)
        add("第九章：生命档位超出 0~4");
      if ((p.chapter9SecretChallengeSelectedLifeTier || 0) > (p.chapter9SecretChallengeLifeTier || 0))
        add("第九章：选用的生命档位高于已解锁档位");
      if ((p.chapter9Phase2Step || 0) > 4)
        add("第九章里层：剧情阶段超出 0~4");
      if (p.chapter9Phase2Passed && !p.chapter9Phase2Begin)
        add("第九章里层：已通关但未入场");
    }

    let bad = 0;
    for (const r of state.save.gameRecord.records) {
      for (const d of DIFFS) {
        const lv = r.levels?.[d];
        if (!lv) continue;
        if (lv.score < 0 || lv.score > 1000000 || lv.acc < 0 || lv.acc > 100) bad++;
      }
    }
    if (bad) add(`成绩：${bad} 条记录的分值或 ACC 超出合法范围`);
    return out;
  }

  /* ------------------------------------------------------------------ */
  /* API                                                                 */
  /* ------------------------------------------------------------------ */

  async function api(path, body) {
    const res = await fetch(path, {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-PhiSave-Token": state.token },
      body: JSON.stringify(body ?? {}),
    });
    if (!res.ok) {
      let msg = res.statusText;
      try { msg = (await res.json()).error || msg; } catch (e) { /* ignore */ }
      throw new Error(msg);
    }
    return res;
  }

  function toast(msg, kind = "") {
    const el = document.createElement("div");
    el.className = "toast " + kind;
    el.textContent = msg;
    $("#toast").appendChild(el);
    setTimeout(() => el.remove(), 3600);
  }

  function download(blob, name) {
    const a = document.createElement("a");
    a.href = URL.createObjectURL(blob);
    a.download = name;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 4000);
  }

  /* ------------------------------------------------------------------ */
  /* 打开 / 导出                                                         */
  /* ------------------------------------------------------------------ */

  async function openBytes(buf, name) {
    const res = await fetch("/api/open", {
      method: "POST",
      headers: { "X-PhiSave-Token": state.token, "X-Filename": encodeURIComponent(name) },
      body: buf,
    });
    const data = await res.json();
    if (!res.ok) throw new Error(data.error || "无法解析存档");
    adopt(data);
  }

  function adopt(data) {
    state.sid = data.sid;
    state.filename = data.filename || "game_record.dat";
    state.size = data.size;
    state.save = data.save;
    state.warnings = data.warnings || [];
    state.profile = data.profile || null;
    state.dirty = false;
    state.view = "overview";
    state.jsonDraft = null;
    state.rec.sel.clear();
    state.diff = null;
    state.diffLoading = false;
    undoStack.length = 0;
    redoStack.length = 0;
    gestureBefore = null;
    lastCommitAt = 0;
    render();
  }

  async function openFile(file) {
    try {
      const buf = await file.arrayBuffer();
      state.cloud = null;
      state.profile = null;
      await openBytes(buf, file.name);
      toast("已载入 " + file.name, "ok");
    } catch (err) {
      toast(err.message, "bad");
    }
  }

  async function exportSave() {
    if (!state.save) return;
    if (state.mobile) {
      toast("移动端不支持保存到本地文件，请用「上传云端」写回 TapTap 云存档", "bad");
      return;
    }
    const n = checkIssues().length;
    if (n && !confirm(`当前存档有 ${n} 项不合规提示，游戏可能不识别。仍要导出吗？`)) return;
    try {
      const res = await api("/api/build", { sid: state.sid, save: state.save });
      const blob = await res.blob();
      download(blob, state.filename || "game_record.dat");
      state.dirty = false;
      render();
      toast("已导出，可放回游戏目录或用云端上传", "ok");
    } catch (err) {
      toast(err.message, "bad");
    }
  }

  async function downloadOriginal() {
    if (state.mobile) {
      toast("移动端不支持保存到本地文件", "bad");
      return;
    }
    try {
      const res = await api("/api/revert", { sid: state.sid });
      download(await res.blob(), "original_" + (state.filename || "game_record.dat"));
    } catch (err) {
      toast(err.message, "bad");
    }
  }

  /* ------------------------------------------------------------------ */
  /* 结构修改                                                            */
  /* ------------------------------------------------------------------ */

  const P = () => state.save.gameProgress;

  function touch() {
    commitGesture();
    state.dirty = true;
    syncHeader();
  }

  function setProgressFlag(key, val, opts = {}) {
    const p = P();
    p[key] = val;
    if (val) {
      // 向上补齐前置
      const chain = opts.chain || [];
      for (const c of chain) p[c] = true;
    } else if (opts.clearOnFalse) {
      for (const c of opts.clearOnFalse) {
        if (typeof p[c] === "boolean") p[c] = false;
      }
    }
    touch();
  }

  function clearChapter9() {
    const p = P();
    if (p._version < 5) return;
    p.chapter9UnlockBegin = false;
    p.chapter9SecretChallengePendingLifeUnlock = false;
    p.chapter9SongUnlocked = 0;
    p.chapter9SecretChallengeLifeTier = 0;
    p.chapter9SecretChallengeSelectedLifeTier = 0;
    p.chapter9SecretPassword = "0";
    if (p._version >= 6) {
      p.chapter9Phase2SongUnlocked = 0;
      p.chapter9Phase2Begin = false;
      p.chapter9Phase2Passed = false;
      p.c9BaselineChallengeReached = false;
      p.chapter9Phase2Step = 0;
    }
  }

  function chapter9Active() {
    const p = P();
    return !!(p.chapter9UnlockBegin || p.chapter9SongUnlocked || p.chapter9Phase2Begin ||
      p.chapter9Phase2SongUnlocked || p.chapter9Phase2Step || p.chapter9Phase2Passed);
  }

  function setCh8Step(idx) {
    const p = P();
    const flags = ["chapter8UnlockBegin", "chapter8UnlockSecondPhase", "chapter8Passed"];
    const turningOff = p.chapter8Passed && idx < 2;
    if (turningOff && chapter9Active()) {
      if (!confirm("回退第八章会同时清空整个第九章进度（防止出现非法存档）。\n\n要继续吗？")) return;
      clearChapter9();
    }
    flags.forEach((f, i) => { p[f] = i <= idx; });
    touch();
    render();
  }

  /* ------------------------------------------------------------------ */
  /* 渲染骨架                                                            */
  /* ------------------------------------------------------------------ */

  const NAV = [
    ["overview", "总览", "◈"],
    ["story", "剧情进度", "≡"],
    ["chapters", "章节解锁", "▤"],
    ["records", "成绩记录", "♪"],
    ["resources", "货币与解锁", "◉"],
    ["keys", "收藏与 Key", "▦"],
    ["settings", "游戏设置", "⚙"],
    ["profile", "玩家资料", "☺"],
    ["json", "原始数据", "{}"],
    ["diff", "改动预览", "⇄"],
  ];

  function renderNav() {
    const nav = $("#nav");
    nav.innerHTML = NAV.map(([id, label, ic]) => {
      const on = state.view === id && state.save;
      return `<div class="nav-item ${on ? "on" : ""}" data-act="nav" data-arg="${id}" ${state.save ? "" : 'style="opacity:.4"'}>
        <span class="ic">${ic}</span><span>${label}</span></div>`;
    }).join("");
  }

  function renderFileCard() {
    const card = $("#filecard");
    if (!state.save) {
      const tip = state.mobile ? "连接云存档开始" : "拖入 game_record.dat 开始";
      card.innerHTML = `<div class="fname" id="fname">未打开存档</div><div class="fmeta" id="fmeta"><span>${tip}</span></div>`;
      return;
    }
    const p = state.save.gameProgress;
    const badges = [
      `<span class="vpill">进度 v${p._version}</span>`,
      `<span class="vpill">Key v${state.save.gameKey._version}</span>`,
      `<span class="vpill">成绩 v${state.save.gameRecord._version}</span>`,
    ].join("");
    card.innerHTML = `
      <div class="fname" id="fname">${esc(state.filename)}</div>
      <div class="fmeta" id="fmeta"><span><b>${(state.size / 1024).toFixed(1)}</b> KB</span>
        <span><b>${state.save.gameRecord.records.length}</b> 首曲目</span></div>
      <div class="fmeta">${badges}</div>
      ${state.cloud ? `<div><span class="cloud-chip"><span class="dot"></span>${esc(state.profile?.nickname || "云端")}</span></div>` : ""}
    `;
  }

  function syncHeader() {
    renderFileCard();
    const cb = document.getElementById("cloudbtn");
    if (cb) cb.textContent = state.cloud ? "☁ 云端已连接" : "☁ 连接云存档";
    const actions = $("#actions");
    if (!state.save) {
      actions.innerHTML = state.mobile
        ? `<button class="btn primary" data-act="cloud-open">☁ 连接云存档</button>`
        : `<button class="btn primary" data-act="pick">打开存档</button>`;
      return;
    }
    actions.innerHTML = `
      ${state.dirty ? `<span class="badge warn">未导出</span>` : `<span class="badge ok">已同步</span>`}
      <button class="btn sm ghost" data-act="undo" title="撤销（Ctrl+Z）" ${undoStack.length ? "" : "disabled"}>↶ 撤销</button>
      <button class="btn sm ghost" data-act="redo" title="重做（Ctrl+Y）" ${redoStack.length ? "" : "disabled"}>↷ 重做</button>
      ${state.mobile ? "" : `<button class="btn sm" data-act="backup">原始备份</button>`}
      ${state.cloud ? `<button class="btn sm" data-act="upload">上传云端</button>` : ""}
      ${state.mobile ? "" : `<button class="btn primary" data-act="export">导出存档</button>`}
    `;
  }

  function render(preserve = true) {
    renderNav();
    syncHeader();
    const active = document.activeElement;
    const aid = active && active.id ? active.id : null;
    const s0 = active && "selectionStart" in active ? active.selectionStart : null;
    const s1 = active && "selectionEnd" in active ? active.selectionEnd : null;

    const view = $("#view");
    const [title, sub] = TITLES[state.view] || TITLES.overview;
    $("#title").textContent = title;
    $("#sub").textContent = state.save ? sub : "读取、编辑并重新打包 Phigros 云存档";
    view.innerHTML = !state.save ? viewEmpty() : VIEWS[state.view]();

    // 半选状态只能用 JS 设置，HTML 的 checked 表达不了
    for (const box of view.querySelectorAll("[data-indeterminate]")) {
      box.indeterminate = true;
    }

    if (aid) {
      const el = document.getElementById(aid);
      if (el) {
        el.focus();
        if (s0 != null && el.setSelectionRange) {
          try { el.setSelectionRange(s0, s1); } catch (e) { /* ignore */ }
        }
      }
    }
  }

  const TITLES = {
    overview: ["总览", "一眼看清这份存档的进度与状态"],
    story: ["剧情进度", "第八章与第九章的表层 / 里层节点"],
    chapters: ["章节解锁", "按游戏规则补齐全章节的开放条件"],
    records: ["成绩记录", "逐曲编辑分数、ACC 与 FC 标记"],
    resources: ["货币与解锁", "Data 货币、课题分与各类解锁位"],
    keys: ["收藏与 Key", "收藏品阅读、单曲、曲绘、头像的解锁状态"],
    settings: ["游戏设置", "判定、音量、延迟等本机设置"],
    profile: ["玩家资料", "签名、头像与背景"],
    json: ["原始数据", "直接编辑完整的存档结构"],
    diff: ["改动预览", "当前存档与打开时的原始文件逐项对比"],
  };

  function viewEmpty() {
    if (state.mobile) {
      return `
      <div class="drop" id="drop">
        <div class="arrow">☁</div>
        <h3>连接云存档开始</h3>
        <p>手机上的 WebView 不支持选本地文件，请直接读取 TapTap 云存档：输入 sessionToken，下载、编辑后再上传回去。</p>
        <div style="margin-top:22px"><button class="btn primary" data-act="cloud-open">连接云存档</button></div>
        <div class="hint" style="margin-top:26px;max-width:560px;margin-left:auto;margin-right:26px">
          sessionToken 只在手机本地使用，不会上传到第三方服务器。上传前会自动回读校验 MD5，校验不通过会中止。
        </div>
      </div>`;
    }
    return `
      <div class="drop" id="drop">
        <div class="arrow">⇩</div>
        <h3>把 game_record.dat 拖到这里</h3>
        <p>也可以点击选择文件。存档会在本地解析，不会上传到任何服务器。</p>
        <div style="margin-top:22px"><button class="btn primary" data-act="pick">选择存档文件</button></div>
        <div class="hint" style="margin-top:26px;max-width:560px;margin-left:auto;margin-right:auto">
          云存档可以从 TapTap 账号同步获取：连接云存档 → 输入 sessionToken → 下载。
          也可以使用命令行 <span class="mono">python -m phisave fetch --token …</span>
        </div>
      </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：总览                                                          */
  /* ------------------------------------------------------------------ */

  function prefixCount(list) {
    let n = 0;
    for (const v of list) { if (!v) break; n++; }
    return n;
  }

  function chapterState() {
    const p = P();
    const ch8 = {
      steps: prefixCount([p.chapter8UnlockBegin, p.chapter8UnlockSecondPhase, p.chapter8Passed]),
      songs: popcount(p.chapter8SongUnlocked || 0),
    };
    const ch9 = p._version >= 5 ? {
      steps: prefixCount([p.chapter9UnlockBegin, (p.chapter9SecretPassword || "0") !== "0"]),
      songs: popcount(p.chapter9SongUnlocked || 0),
    } : null;
    const p2 = p._version >= 6 ? {
      steps: prefixCount([p.chapter9Phase2Begin, p.c9BaselineChallengeReached, p.chapter9Phase2Passed]),
      songs: popcount(p.chapter9Phase2SongUnlocked || 0),
    } : null;
    return { ch8, ch9, p2 };
  }

  function viewOverview() {
    const p = P();
    const rks = computeRks();
    const st = computeStats();
    const cs = chapterState();
    const rankLv = Math.floor((p.challengeModeRank || 0) / 100);
    const rankColor = ["", "绿", "蓝", "红", "金", "彩"][rankLv] || "—";

    const issues = checkIssues();
    const fmtWarn = (state.warnings || []).map((w) => `<div class="row" style="gap:8px;align-items:flex-start"><span class="badge warn">格式</span><span class="small">${esc(w)}</span></div>`).join("");
    const issueHtml = issues.length
      ? issues.map((it) => `<div class="row" style="gap:8px;align-items:flex-start"><span class="badge bad">问题</span><span class="small">${esc(it.text)}</span></div>`).join("")
      : `<div class="row" style="gap:8px"><span class="badge ok">正常</span><span class="small muted">没有发现明显不合法的组合</span></div>`;
    const fixBtn = issues.length ? `<div style="margin-top:12px"><button class="btn sm" data-act="fix-all">一键修复 ${issues.length} 项</button></div>` : "";

    return `
    <div class="grid g4">
      ${statCard("RANKING SCORE", rks.toFixed(4), "")}
      ${statCard("课题模式", fmt(p.challengeModeRank || 0), rankColor)}
      ${statCard("谱面成绩", fmt(st.charts), `Φ ${st.phi} · FC ${st.fc}`)}
      ${(() => {
        const m = p.money || [0, 0, 0, 0, 0];
        for (let i = 4; i >= 0; i--) if (m[i]) return statCard("Data 货币", fmt(m[i]), MONEY_UNITS[i]);
        return statCard("Data 货币", "0", "KB");
      })()}
    </div>

    <div class="grid top" style="grid-template-columns:1.35fr .85fr;margin-top:16px">
      <div class="card">
        <div class="card-h">
          <div><h2>章节进度</h2><div class="sub">点击进度条可直接跳转对应节点</div></div>
          <button class="btn sm ghost" data-act="nav" data-arg="story">详细编辑 →</button>
        </div>
        ${chapterRow("第八章 · 凌日潮汐", cs.ch8, 3, 6, "story")}
        ${cs.ch9 ? chapterRow("第九章 · 表层", cs.ch9, 2, 6, "story") : ""}
        ${cs.p2 ? chapterRow("第九章 · 里层", cs.p2, 3, 6, "story") : ""}
      </div>

      <div class="card">
        <div class="card-h"><div><h2>存档信息</h2><div class="sub">结构版本与文件</div></div></div>
        <div class="kv">
          <div class="k">文件名</div><div class="v">${esc(state.filename)}</div>
          <div class="k">大小</div><div class="v">${fmt(state.size)} 字节</div>
          <div class="k">progress</div><div class="v">v${p._version}</div>
          <div class="k">gameKey</div><div class="v">v${state.save.gameKey._version}</div>
          <div class="k">gameRecord</div><div class="v">v${state.save.gameRecord._version}</div>
          <div class="k">曲目</div><div class="v">${state.save.gameRecord.records.length} 首 / ${state.save.gameKey.keyList.length} 个 Key</div>
        </div>
        <div style="height:14px"></div>
        ${fmtWarn}${issueHtml}${fixBtn}
      </div>
    </div>

    <div class="card" style="margin-top:16px">
      <div class="card-h"><div><h2>快捷操作</h2><div class="sub">批量调整剧情节点，改动只在本机内存中，导出后才生效</div></div></div>
      <div class="row" style="flex-wrap:wrap">
        <button class="btn" data-act="quick" data-arg="ch8">第八章全通关</button>
        <button class="btn" data-act="quick" data-arg="ch9">第九章表层全解锁</button>
        <button class="btn" data-act="quick" data-arg="ch9p2">第九章里层全解锁</button>
        <button class="btn ghost" data-act="quick" data-arg="unlock-songs">解锁全部单曲</button>
        <button class="btn" data-act="nav" data-arg="chapters">全章节解锁 →</button>
        <button class="btn ghost" data-act="quick" data-arg="unlock-ill">解锁全部曲绘</button>
        <button class="btn danger" data-act="quick" data-arg="reset-ch89">回退到第八章入场</button>
      </div>
    </div>`;
  }

  function statCard(k, v, u) {
    return `<div class="card tight"><div class="stat"><div class="k">${k}</div>
      <div class="v">${v}${u ? `<span class="u">${esc(u)}</span>` : ""}</div></div></div>`;
  }

  function chapterRow(name, s, totalSteps, totalSongs, go) {
    const done = s.steps + s.songs;
    const total = totalSteps + totalSongs;
    const pct = Math.round((done / total) * 100);
    const cls = pct >= 100 ? "ok" : pct > 0 ? "warn" : "";
    const label = pct >= 100 ? "全部完成" : pct > 0 ? "进行中" : "未开始";
    return `
      <div style="padding:12px 0;border-bottom:1px solid var(--line-soft);cursor:pointer" data-act="nav" data-arg="${go}">
        <div class="spread" style="margin-bottom:8px">
          <div class="row" style="gap:9px"><span style="font-size:13px">${name}</span>
            <span class="badge ${cls}">${label}</span></div>
          <span class="small muted mono">${s.steps}/${totalSteps} 阶段 · ${s.songs}/${totalSongs} 曲目</span>
        </div>
        <div class="bar"><i style="width:${pct}%"></i></div>
      </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：剧情                                                          */
  /* ------------------------------------------------------------------ */

  function stepHtml(labels, doneCount, clickable) {
    const width = labels.length >= 3 ? 660 : 340;
    return `<div class="steps" style="max-width:${width}px">${labels.map((l, i) => {
      const done = i < doneCount;
      const cur = i === doneCount - 1;
      return `<div class="step ${done ? "done" : ""} ${cur ? "cur" : ""}">
        <div class="step-dot" ${clickable ? `data-act="step" data-arg="${clickable}:${i}"` : ""}>${done ? "✓" : i + 1}</div>
        <span class="step-label">${l}</span>
        ${i < labels.length - 1 ? '<div class="step-line"></div>' : ""}
      </div>`;
    }).join("")}</div>`;
  }

  function chipsHtml(list, mask, chapter) {
    return `<div class="chips">${list.map(([id, name], i) => {
      const on = (mask >> i) & 1;
      const info = songInfo(id);
      return `<div class="chip ${on ? "on" : ""}" data-act="chip" data-arg="${chapter}:${i}" title="${esc(id)}">
        <span class="mark">✓</span>
        <span class="nm">${esc(info?.name || name)}</span>
      </div>`;
    }).join("")}</div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：章节解锁                                                      */
  /* ------------------------------------------------------------------ */

  const CH_GROUPS = [
    ["main", "主线章节", "按前一章的通关成绩逐章开放"],
    ["side", "支线章节", "由主线成绩或收集品触发"],
    ["ex", "精选集", "随版本开放，单曲需在游戏内用 Data 解锁"],
  ];

  function chList() { return state.chapters || []; }

  function chSongs(code) {
    const c = chList().find((x) => x.code === code);
    return c ? c.songs : [];
  }

  function chFind(code, kw) {
    const k = kw.toLowerCase();
    return chSongs(code).find((id) => id.toLowerCase().includes(k)) || "";
  }

  function findRec(songId) {
    if (!songId) return null;
    const list = state.save.gameRecord.records;
    return list.find((r) => r.name === songId || r.name === songId + ".0") ||
      list.find((r) => r.name.replace(/\.0$/, "") === songId) || null;
  }

  function songHasScore(songId, min) {
    const rec = findRec(songId);
    if (!rec) return false;
    for (const d of DIFFS) {
      const lv = rec.levels?.[d];
      if (lv && lv.score >= min) return true;
    }
    return false;
  }

  function songHasA(songId) { return songHasScore(songId, 880000); }

  /** 给曲目补一个 A 级成绩；已有 A 时不动 */
  function fillSongA(songId) {
    if (!songId || songHasA(songId)) return false;
    const recs = state.save.gameRecord.records;
    let rec = findRec(songId);
    if (!rec) {
      rec = { name: songId + ".0", unlock: 0, fc: 0, levels: {}, _extra: "" };
      recs.push(rec);
    }
    rec.levels = rec.levels || {};
    rec.levels.EZ = { score: 890000, acc: 89.0 };
    rec.unlock = (rec.unlock || 0) | (1 << DIFFS.indexOf("EZ"));
    return true;
  }

  function legacyACount() {
    let n = 0;
    for (const id of chSongs("MainStoryLegacy")) {
      const rec = findRec(id);
      if (!rec) continue;
      for (const d of DIFFS) {
        const lv = rec.levels?.[d];
        if (lv && lv.score >= 880000) n++;
      }
    }
    return n;
  }

  function chPlayed(code) {
    let n = 0;
    for (const id of chSongs(code)) {
      const rec = findRec(id);
      if (rec && rec.levels && Object.keys(rec.levels).length) n++;
    }
    return n;
  }

  const CH_RULES = {
    MainStoryLegacy: {
      cond: "游戏默认开放（原第 1~4 章合并）",
      open: () => true,
      noAction: true,
    },
    MainStory5: {
      cond: "Legacy 任意难度累计 6 个 A 评价",
      open: () => !!P().legacyChapterFinished || legacyACount() >= 6,
      note: () => `${Math.min(legacyACount(), 6)} / 6 个 A`,
      action: () => {
        for (const id of chSongs("MainStoryLegacy").slice(0, 6)) fillSongA(id);
        P().legacyChapterFinished = true;
        const sp = chFind("MainStory5", "spasmodic");
        if (sp) { P().unlockFlagOfSpasmodic = 15; fillSongA(sp); }
      },
    },
    MainStory6: {
      cond: "Leave All Behind 任意难度达到 A",
      open: () => songHasA(chFind("MainStory5", "leaveallbehind")),
      note: () => (songHasA(chFind("MainStory5", "leaveallbehind")) ? "前置已达成" : "前置未达成"),
      action: () => {
        const sp = chFind("MainStory5", "spasmodic");
        const lab = chFind("MainStory5", "leaveallbehind");
        if (sp) { P().unlockFlagOfSpasmodic = 15; fillSongA(sp); }
        if (lab) fillSongA(lab);
        const ig = chFind("MainStory6", "igallta");
        if (ig) { P().unlockFlagOfIgallta = 15; fillSongA(ig); }
      },
    },
    MainStory7: {
      cond: "Igallta 任意难度达到 A",
      open: () => songHasA(chFind("MainStory6", "igallta")),
      note: () => (songHasA(chFind("MainStory6", "igallta")) ? "前置已达成" : "前置未达成"),
      action: () => {
        const ig = chFind("MainStory6", "igallta");
        if (ig) { P().unlockFlagOfIgallta = 15; fillSongA(ig); }
        const rr = chFind("MainStory7", "rrharil");
        if (rr) { P().unlockFlagOfRrharil = 15; fillSongA(rr); }
      },
    },
    MainStory8: {
      cond: "Rrhar'il 任意难度达到 A",
      open: () => songHasA(chFind("MainStory7", "rrharil")),
      note: () => (P()._version < 3 ? "当前存档版本不含第八章字段"
        : (songHasA(chFind("MainStory7", "rrharil")) ? "前置已达成" : "前置未达成")),
      action: () => {
        const p = P();
        const rr = chFind("MainStory7", "rrharil");
        if (rr) { p.unlockFlagOfRrharil = 15; fillSongA(rr); }
        if (p._version >= 3) {
          p.chapter8UnlockBegin = true;
          p.chapter8UnlockSecondPhase = true;
          p.chapter8Passed = true;
          p.chapter8SongUnlocked = 0b111111;
        }
        const df = chFind("MainStory8", "distortedfate");
        if (df) fillSongA(df);
      },
    },
    MainStory9: {
      cond: "Distorted Fate 任意难度达到 A",
      open: () => songHasA(chFind("MainStory8", "distortedfate")),
      note: () => (P()._version < 5 ? "当前存档版本不含第九章字段"
        : (songHasA(chFind("MainStory8", "distortedfate")) ? "前置已达成" : "前置未达成")),
      action: () => {
        const p = P();
        const df = chFind("MainStory8", "distortedfate");
        if (df) fillSongA(df);
        if (p._version >= 3) {
          p.chapter8UnlockBegin = true;
          p.chapter8UnlockSecondPhase = true;
          p.chapter8Passed = true;
          p.chapter8SongUnlocked = 0b111111;
        }
        if (p._version >= 5) {
          p.chapter9UnlockBegin = true;
          p.chapter9SongUnlocked = 0b111111;
          p.chapter9SecretChallengeLifeTier = 4;
          p.chapter9SecretChallengeSelectedLifeTier = 4;
        }
        if (p._version >= 6) {
          p.chapter9Phase2Begin = true;
          p.c9BaselineChallengeReached = true;
          p.chapter9Phase2Passed = true;
          p.chapter9Phase2SongUnlocked = 0b111111;
          p.chapter9Phase2Step = 4;
        }
      },
    },
    SideStory1: {
      cond: "随主线开放（完成第五章后）",
      open: () => CH_RULES.MainStory5.open(),
      noAction: true,
    },
    SideStory2: {
      cond: "Rrhar'il 任意难度达到 A（与第八章同时开放）",
      open: () => songHasA(chFind("MainStory7", "rrharil")),
      action: () => CH_RULES.MainStory8.action(),
    },
    SideStory3: {
      cond: "NO ONE YES MAN 任意难度达到 A",
      open: () => songHasA(chFind("MainStory6", "nooneyesman")),
      note: () => (songHasA(chFind("MainStory6", "nooneyesman")) ? "前置已达成" : "前置未达成"),
      action: () => {
        const s6 = chFind("MainStory6", "nooneyesman");
        if (s6) fillSongA(s6);
      },
    },
    SideStory4: {
      cond: "在游戏内阅读收集品《档案·无相乡调查报告》",
      open: () => false,
      note: () => "收集品掉落，无法直接写入",
      noAction: true,
    },
  };

  function unlockAllChapters() {
    for (const id of chSongs("MainStoryLegacy").slice(0, 6)) fillSongA(id);
    P().legacyChapterFinished = true;
    for (const code of ["MainStory5", "MainStory6", "MainStory7", "MainStory8", "MainStory9", "SideStory2", "SideStory3"]) {
      const r = CH_RULES[code];
      if (r && r.action) r.action();
    }
  }

  function chapterCard(ch) {
    const rule = CH_RULES[ch.code] || { cond: "随版本开放", open: () => true, noAction: true };
    const open = rule.open();
    const total = ch.songs.length;
    const played = chPlayed(ch.code);
    const note = rule.note ? rule.note() : "";
    const canAct = !rule.noAction && !!rule.action;
    const special = ch.code === "SideStory4";
    return `<div class="card ch-card">
      <div class="row" style="align-items:flex-start;gap:10px">
        <div style="min-width:0;flex:1">
          <div class="ch-name">${esc(ch.name)}</div>
          <div class="ch-meta">${total} 首曲目 · 已游玩 <b class="mono">${played}</b></div>
        </div>
        <span class="badge ${special ? "warn" : open ? "ok" : ""}">${special ? "需收集品" : open ? "已开放" : "未开放"}</span>
      </div>
      <div class="ch-cond">${esc(rule.cond)}${note ? `<br /><b>${esc(note)}</b>` : ""}</div>
      <div style="margin-top:auto;padding-top:4px">
        ${canAct
          ? `<button class="btn sm ${open ? "ghost" : ""}" data-act="unlock-ch" data-arg="${ch.code}">${open ? "补齐章节内曲目" : "解锁本章"}</button>`
          : `<span class="small muted">无需操作</span>`}
      </div>
    </div>`;
  }

  function viewChapters() {
    if (!chList().length) {
      return `<div class="card"><div class="sub">章节数据缺失，请确认 phisave/data/chapters.json 是否完整。</div></div>`;
    }
    const mainAndSide = chList().filter((c) => c.group !== "ex");
    const countable = mainAndSide.filter((c) => c.code !== "SideStory4");
    const opened = countable.filter((c) => (CH_RULES[c.code] ? CH_RULES[c.code].open() : true)).length;
    const out = [];

    out.push(`<div class="card" style="margin-bottom:18px">
      <div class="card-h">
        <div><h2>章节解锁</h2><div class="sub">存档里没有独立的「章节锁」字段，章节是否开放由前置曲目的成绩实时判定</div></div>
        <button class="btn primary sm" data-act="unlock-all">一键解锁全部</button>
      </div>
      <div class="row" style="gap:10px;flex-wrap:wrap;margin-top:8px">
        <span class="badge ${opened === countable.length ? "ok" : "warn"}">${opened} / ${countable.length} 章已开放</span>
        <span class="small muted">解锁只在该曲目没有 A 级成绩时写入 890000 / 89.0%，不会覆盖更好的记录</span>
      </div>
    </div>`);

    for (const [g, title, desc] of CH_GROUPS) {
      const list = chList().filter((c) => c.group === g);
      if (!list.length) continue;
      const collapsed = g === "ex" && !state.chEx;
      out.push(`<div class="row" style="margin:22px 0 10px;align-items:center;gap:10px">
        <span class="eyebrow">${title}</span>
        <span class="muted small" style="font-weight:400">${desc}</span>
        <div style="flex:1"></div>
        ${g === "ex" ? `<button class="btn sm ghost" data-act="ch-ex">${state.chEx ? "收起" : `展开 ${list.length} 个`}</button>` : ""}
      </div>`);
      if (!collapsed) out.push(`<div class="ch-grid">${list.map(chapterCard).join("")}</div>`);
    }
    return out.join("");
  }

  function viewStory() {
    const p = P();
    const st8 = prefixCount([p.chapter8UnlockBegin, p.chapter8UnlockSecondPhase, p.chapter8Passed]);
    const out = [];

    out.push(`<div class="card" style="margin-bottom:16px">
      <div class="card-h">
        <div><h2>第八章 · 凌日潮汐</h2><div class="sub">入场 → 第二阶段 → 通关，曲目单独控制</div></div>
        <span class="badge ${st8 === 3 ? "ok" : st8 ? "warn" : ""}">${st8 === 3 ? "已通关" : st8 ? "进行中" : "未开始"}</span>
      </div>
      ${stepHtml(["入场", "第二阶段", "通关"], st8, "ch8")}
      <div class="eyebrow" style="margin-bottom:9px">曲目解锁 · ${popcount(p.chapter8SongUnlocked || 0)}/6</div>
      ${chipsHtml(CH8, p.chapter8SongUnlocked || 0, "ch8")}
    </div>`);

    if (p._version >= 5) {
      const songs = popcount(p.chapter9SongUnlocked || 0);
      const passed = (p.chapter9SecretPassword || "0") !== "0";
      const st9 = prefixCount([p.chapter9UnlockBegin, passed]);
      const tier = p.chapter9SecretChallengeLifeTier || 0;
      out.push(`<div class="card" style="margin-bottom:16px">
        <div class="card-h">
          <div><h2>第九章 · 表层</h2><div class="sub">入场 → 曲目推进 → 隐藏曲密码挑战</div></div>
          <span class="badge ${st9 === 2 && songs === 6 ? "ok" : st9 ? "warn" : ""}">${passed ? "密码已填写" : st9 ? "进行中" : "未开始"}</span>
        </div>
        ${stepHtml(["入场", "密码挑战通过"], st9, "ch9")}
        <div class="eyebrow" style="margin-bottom:9px">曲目解锁 · ${songs}/6</div>
        ${chipsHtml(CH9, p.chapter9SongUnlocked || 0, "ch9")}

        <div class="grid g2" style="margin-top:18px">
          <div class="field">
            <label>已解锁生命档位（游戏内挑战难度）</label>
            <select id="lifeTier" data-bind="gameProgress.chapter9SecretChallengeLifeTier" data-kind="int">
              ${LIFE_TIERS.map((v, i) => `<option value="${i}" ${i === tier ? "selected" : ""}>档位 ${i} · ${v} 生命</option>`).join("")}
            </select>
            <div class="hint">修改后需在游戏内完成对应挑战才会生效；这里只是写入已解锁上限。</div>
          </div>
          <div class="field">
            <label>当前选用的生命档位</label>
            <select id="selTier" data-bind="gameProgress.chapter9SecretChallengeSelectedLifeTier" data-kind="int">
              ${LIFE_TIERS.map((v, i) => `<option value="${i}" ${i === (p.chapter9SecretChallengeSelectedLifeTier || 0) ? "selected" : ""}>档位 ${i} · ${v} 生命</option>`).join("")}
            </select>
            <div class="hint">不能高于已解锁档位，超出会被游戏忽略。</div>
          </div>
        </div>

        <div class="field" style="margin-top:14px">
          <label>隐藏曲密码（游戏内自行解出后填入，工具不内置、不猜测）</label>
          <input type="text" id="c9pass" class="mono" style="max-width:420px" data-bind="gameProgress.chapter9SecretPassword" data-kind="str"
                 value="${esc(p.chapter9SecretPassword || "0")}" placeholder="0" />
          <div class="hint">留空或 0 表示尚未通过密码环节。</div>
        </div>
      </div>`);
    }

    if (p._version >= 6) {
      const songs = popcount(p.chapter9Phase2SongUnlocked || 0);
      const st2 = prefixCount([p.chapter9Phase2Begin, p.c9BaselineChallengeReached, p.chapter9Phase2Passed]);
      out.push(`<div class="card">
        <div class="card-h">
          <div><h2>第九章 · 里层</h2><div class="sub">Rework 重演 → Ametrine → Petrichor → 基准测试</div></div>
          <span class="badge ${p.chapter9Phase2Passed ? "ok" : st2 ? "warn" : ""}">${p.chapter9Phase2Passed ? "已通关" : st2 ? "进行中" : "未开始"}</span>
        </div>
        ${stepHtml(["入场", "最终挑战", "通关"], st2, "ch9p2")}
        <div class="eyebrow" style="margin-bottom:9px">曲目解锁 · ${songs}/6</div>
        ${chipsHtml(CH9P2, p.chapter9Phase2SongUnlocked || 0, "ch9p2")}
        <div class="field" style="margin-top:18px;max-width:420px">
          <label>剧情阶段 chapter9Phase2Step</label>
          <select id="p2step" data-bind="gameProgress.chapter9Phase2Step" data-kind="int">
            ${STEP_LABEL.map((l, i) => `<option value="${i}" ${i === (p.chapter9Phase2Step || 0) ? "selected" : ""}>${i} · ${l}</option>`).join("")}
          </select>
          <div class="hint">阶段与曲目解锁是两条独立数据，游戏按阶段播剧情、按位解锁曲目。</div>
        </div>
      </div>`);
    }

    return out.join("");
  }

  /* ------------------------------------------------------------------ */
  /* 视图：成绩                                                          */
  /* ------------------------------------------------------------------ */

  function filteredRows() {
    const diff = state.rec.diff;
    const q = state.rec.q.trim().toLowerCase();
    const rows = allRows().filter((row) => {
      if (q) {
        const hay = (row.name + " " + songName(row.name)).toLowerCase();
        if (!hay.includes(q)) return false;
      }
      if (!rowHasDiff(row, diff)) return false;
      if (state.rec.only && !row.r?.levels?.[diff]) return false;
      return true;
    });
    if (state.rec.sort === "rks") {
      const val = (row) => songRks(row.r?.levels?.[diff]?.acc ?? 0, songConst(row.name, diff));
      rows.sort((a, b) => val(b) - val(a));
    } else if (state.rec.sort === "score") {
      rows.sort((a, b) => (b.r?.levels?.[diff]?.score ?? -1) - (a.r?.levels?.[diff]?.score ?? -1));
    } else if (state.rec.sort === "name") {
      rows.sort((a, b) => songName(a.name).localeCompare(songName(b.name), "zh-CN"));
    }
    return rows;
  }

  function viewRecords() {
    const recs = state.save.gameRecord.records;
    const diff = state.rec.diff;
    const rows = filteredRows();

    const total = recs.filter((r) => r.levels?.[diff]).length;
    const sel = state.rec.sel;
    const nSel = sel.size;
    const visibleSel = rows.filter(({ key }) => sel.has(key)).length;
    const allSel = rows.length > 0 && visibleSel === rows.length;
    const someSel = visibleSel > 0 && !allSel;

    return `
    <div class="card tight" style="margin-bottom:16px">
      <div class="row" style="flex-wrap:wrap;gap:10px">
        <div class="seg">${ACTIVE_DIFFS.map((d) => `<button class="${d === diff ? "on" : ""}" data-act="diff" data-arg="${d}">${DIFF_LABEL[d]}</button>`).join("")}</div>
        <input type="text" id="recq" placeholder="搜索曲名 / ID" value="${esc(state.rec.q)}" data-act="recq" style="width:200px" />
        <select id="recsort" data-act="recsort">
          <option value="index" ${state.rec.sort === "index" ? "selected" : ""}>游戏顺序</option>
          <option value="rks" ${state.rec.sort === "rks" ? "selected" : ""}>按单曲 RKS</option>
          <option value="score" ${state.rec.sort === "score" ? "selected" : ""}>按分数</option>
          <option value="name" ${state.rec.sort === "name" ? "selected" : ""}>按曲名</option>
        </select>
        <label class="row small muted" style="gap:6px;cursor:pointer" title="只列出存档里已有当前难度成绩的曲目；不勾则连同曲库中未游玩的曲目一起列出">
          <input type="checkbox" id="reconly" ${state.rec.only ? "checked" : ""} data-act="reconly" /> 仅显示已游玩
        </label>
        <div style="flex:1"></div>
        <span class="small muted">显示 <b class="mono">${rows.length}</b> · ${diff} 已有成绩 <b class="mono">${total}</b></span>
      </div>
      <div class="row" style="flex-wrap:wrap;gap:8px;margin-top:12px;padding-top:12px;border-top:1px solid var(--line-soft)">
        <span class="small ${nSel ? "" : "muted"}" id="selhint">
          ${nSel
            ? `已选 <b class="mono accent">${nSel}</b> 条，批量操作只作用于选中项`
            : `未选，作用于当前筛选结果 <b class="mono">${rows.length}</b> 条`}
        </span>
        <span class="small muted">·</span>
        <input type="number" id="bs" class="mini-input mono" placeholder="分数" min="0" max="1000000" value="${esc(state.rec.bs)}" />
        <input type="number" id="ba" class="mini-input mono" placeholder="ACC" min="0" max="100" step="0.01" value="${esc(state.rec.ba)}" />
        <button class="btn sm" data-act="bulk">应用</button>
        <button class="btn sm ghost" data-act="bulk-phi">全部 Φ</button>
        <button class="btn sm ghost" data-act="bulk-clear">清除成绩</button>
        <div style="flex:1"></div>
        <button class="btn sm ghost" data-act="csv-export">导出 CSV</button>
        <button class="btn sm ghost" data-act="csv-import">导入 CSV</button>
        <button class="btn sm ghost" data-act="sel-all">全选筛选结果</button>
        <button class="btn sm ghost" data-act="sel-none" ${nSel ? "" : "disabled"}>清空选择</button>
      </div>
    </div>

    <div class="tbl-wrap">
      <table class="fixed">
        <thead><tr>
          <th style="width:38px" class="selcol">
            <input type="checkbox" class="sel-box" data-sel-all ${allSel ? "checked" : ""}
                   ${someSel ? 'data-indeterminate="1"' : ""} title="全选 / 取消全选当前筛选结果" />
          </th>
          <th>曲目</th><th style="width:74px">定数</th>
          <th style="width:132px">分数</th><th style="width:126px">ACC</th>
          <th style="width:76px">FC</th><th style="width:96px">单曲 RKS</th><th style="width:76px"></th>
        </tr></thead>
        <tbody>
        ${rows.length ? rows.map((row) => {
          const r = row.r;
          const lv = r?.levels?.[diff];
          const c = songConst(row.name, diff);
          const fcOn = lv ? ((r.fc >> DIFFS.indexOf(diff)) & 1) === 1 : false;
          const key = esc(row.key);
          const on = sel.has(row.key);
          return `<tr class="${on ? "row-sel" : ""}">
            <td class="selcol"><input type="checkbox" class="sel-box" data-sel="${key}" ${on ? "checked" : ""} /></td>
            <td><div class="sname">${esc(songName(row.name))}</div><div class="sid">${esc(r ? r.name : row.name)}</div></td>
            <td class="mono muted">${c != null ? c.toFixed(1) : "—"}</td>
            <td>${lv ? `<input class="mini-input mono" type="number" min="0" max="1000000" value="${lv.score}" data-rec="${row.i}" data-diff="${diff}" data-field="score" data-kind="int" />` : `<span class="muted small">未游玩</span>`}</td>
            <td>${lv ? `<input class="mini-input mono" type="number" min="0" max="100" step="0.0001" value="${(+lv.acc).toFixed(4)}" data-rec="${row.i}" data-diff="${diff}" data-field="acc" data-kind="float" />` : ""}</td>
            <td>${lv ? `<label class="switch"><input type="checkbox" ${fcOn ? "checked" : ""} data-rec="${row.i}" data-diff="${diff}" data-field="fc" data-kind="bool" /><i></i></label>` : ""}</td>
            <td class="mono muted">${lv ? songRks(lv.acc, c).toFixed(2) : "—"}</td>
            <td>${lv ? `<button class="btn sm ghost" data-act="rec-clear" data-key="${key}" data-diff="${diff}">清除</button>` : `<button class="btn sm ghost" data-act="rec-add" data-key="${key}" data-diff="${diff}">添加</button>`}</td>
          </tr>`;
        }).join("") : `<tr><td colspan="8" class="muted small" style="text-align:center;padding:26px">当前难度下没有符合条件的曲目</td></tr>`}
        </tbody>
      </table>
    </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：货币与解锁                                                     */
  /* ------------------------------------------------------------------ */

  function bitRow(label, path, count, names) {
    const v = getPath(state.save, path) || 0;
    const bits = bitsOf(v, count);
    return `<div style="padding:9px 0">
      <div class="row" style="gap:8px;margin-bottom:8px;align-items:baseline">
        <span class="small">${label}</span>
        <span class="small mono muted">0b${bits.slice().reverse().join("")} · ${v}</span>
      </div>
      <div class="bitgrid">${bits.map((b, i) => `
        <div class="bit ${b ? "on" : ""}" data-act="bit" data-arg="${path}:${count}:${i}" title="bit ${i}">
          <span class="n">#${i}</span>${names ? esc(names[i] || "标记") : "标记"}
        </div>`).join("")}</div>
    </div>`;
  }

  function viewResources() {
    const p = P();
    const money = p.money || [0, 0, 0, 0, 0];
    const rankLv = Math.floor((p.challengeModeRank || 0) / 100);
    const rankNum = (p.challengeModeRank || 0) % 100;
    const human = MONEY_UNITS.map((u, i) => (money[i] ? `${fmt(money[i])} ${u}` : null)).filter(Boolean).reverse().join(" ") || "0 KB";

    return `
    <div class="grid g2" style="margin-bottom:16px">
      <div class="card">
        <div class="card-h"><div><h2>Data 货币</h2><div class="sub">${human}</div></div>
          <button class="btn sm ghost" data-act="money-max">全部拉满</button></div>
        <div class="grid" style="grid-template-columns:repeat(5,1fr);gap:10px">
          ${MONEY_UNITS.map((u, i) => `<div class="field">
            <label>${u}</label>
            <input type="number" class="num" min="0" max="32767" value="${money[i] || 0}"
              data-bind="gameProgress.money.${i}" data-kind="int" />
          </div>`).join("")}
        </div>
        <div class="hint" style="margin-top:12px">每格上限 32767（存档用 15 位变长整数）。游戏内正常游玩时进位规则由客户端处理。</div>
      </div>

      <div class="card">
        <div class="card-h"><div><h2>课题模式</h2><div class="sub">challengeModeRank = 等级 × 100 + 定数和</div></div></div>
        <div class="row" style="gap:12px">
          <div class="field" style="flex:1">
            <label>等级（1–5，5 为彩色）</label>
            <select id="rankLv" data-act="rank">
              ${[1, 2, 3, 4, 5].map((v) => `<option value="${v}" ${v === rankLv ? "selected" : ""}>${v} · ${["绿", "蓝", "红", "金", "彩"][v - 1]}</option>`).join("")}
            </select>
          </div>
          <div class="field" style="flex:1">
            <label>定数和（0–99）</label>
            <input type="number" id="rankNum" class="num" min="0" max="99" value="${rankNum}" data-act="rank-num" />
          </div>
          <div class="field" style="flex:1">
            <label>当前值</label>
            <div class="mono" style="padding:7px 0;font-size:18px">${fmt(p.challengeModeRank || 0)}</div>
          </div>
        </div>
      </div>
    </div>

    <div class="card" style="margin-bottom:16px">
      <div class="card-h"><div><h2>隐藏曲解锁位</h2><div class="sub">Spasmodic / Igallta / Rrhar'il 的 4 位标记</div></div></div>
      <div class="grid g3">
        ${bitRow("Spasmodic", "gameProgress.unlockFlagOfSpasmodic", 4)}
        ${bitRow("Igallta", "gameProgress.unlockFlagOfIgallta", 4)}
        ${bitRow("Rrhar'il", "gameProgress.unlockFlagOfRrharil", 4)}
      </div>
    </div>

    <div class="card" style="margin-bottom:16px">
      <div class="card-h"><div><h2>歌曲解锁位</h2><div class="sub">IN 达到 S 后解锁 AT 的曲目；Random 的 6 个切片</div></div></div>
      ${bitRow("flagOfSongRecordKey（AT 解锁）", "gameProgress.flagOfSongRecordKey", 8, SONG_RECORD_KEY)}
      ${p._version >= 2 ? bitRow("randomVersionUnlocked（Random 切片）", "gameProgress.randomVersionUnlocked", 6) : ""}
      ${p._version >= 4 ? bitRow("flagOfSongRecordKeyTakumi（第四章 Takumi）", "gameProgress.flagOfSongRecordKeyTakumi", 3) : ""}
    </div>

    <div class="card">
      <div class="card-h"><div><h2>其它字段</h2><div class="sub">杂项与历史标记，改动前请确认含义</div></div></div>
      <div class="grid g3">
        <div class="field"><label>completed（剧情完成串）</label>
          <input type="text" id="completed" class="mono" value="${esc(p.completed || "")}" data-bind="gameProgress.completed" data-kind="str" /></div>
        <div class="field"><label>songUpdateInfo</label>
          <input type="number" id="songUpdateInfo" class="num" min="0" max="255" value="${p.songUpdateInfo ?? 0}" data-bind="gameProgress.songUpdateInfo" data-kind="int" /></div>
        <div class="field"><label>已读收藏品提示</label>
          <label class="switch" style="margin-top:3px"><input type="checkbox" ${p.alreadyShowCollectionTip ? "checked" : ""} data-bind="gameProgress.alreadyShowCollectionTip" data-kind="bool" /><i></i></label></div>
      </div>
      <div style="margin-top:6px;border-top:1px solid var(--line-soft)">
        ${toggleRow("isFirstRun", "首次运行标记。改成 true 会让游戏重播新手引导，一般保持 false", "gameProgress.isFirstRun")}
        ${toggleRow("legacyChapterFinished", "旧章节（1~7 章）是否全部完成", "gameProgress.legacyChapterFinished")}
        ${toggleRow("alreadyShowAutoUnlockINTip", "自动解锁 IN 的提示是否已展示", "gameProgress.alreadyShowAutoUnlockINTip")}
      </div>
    </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：Key                                                           */
  /* ------------------------------------------------------------------ */

  function viewKeys() {
    const list = state.save.gameKey.keyList;
    const q = state.keys.q.trim().toLowerCase();
    const filtered = list.map((k, i) => ({ k, i })).filter(({ k }) => {
      if (!q) return true;
      return (k.name + " " + songName(k.name)).toLowerCase().includes(q);
    });
    const shown = filtered.slice(0, state.keys.limit);

    return `
    <div class="card tight" style="margin-bottom:16px">
      <div class="row" style="flex-wrap:wrap;gap:10px">
        <input type="text" id="keyq" placeholder="搜索曲名 / Key" value="${esc(state.keys.q)}" data-act="keyq" style="width:230px" />
        <span class="small muted">共 <b class="mono">${filtered.length}</b> 个</span>
        <div style="flex:1"></div>
        <span class="small muted">批量置位：</span>
        ${KEY_TYPE_LABELS.map((l, i) => `<button class="btn sm ghost" data-act="key-all" data-arg="${i}">${l}</button>`).join("")}
      </div>
      <div class="hint" style="margin-top:10px">
        每一位对应一类解锁：0 收藏品碎片已读、1 单曲解锁、2 收藏品获得、3 曲绘、4 头像。
        右边的数字是该类型下已收集的数量，长度必须与置位数量一致。
      </div>
    </div>

    <div class="tbl-wrap">
      <table class="fixed">
        <thead><tr>
          <th>Key</th>
          ${["阅读", "单曲", "收藏", "曲绘", "头像"].map((l) => `<th style="width:74px;text-align:center">${l}</th>`).join("")}
          <th style="width:330px">flag 数值</th>
        </tr></thead>
        <tbody>
        ${shown.map(({ k, i }) => {
          const flags = k.flags || [];
          return `<tr>
            <td><div class="sname">${esc(songName(k.name))}</div><div class="sid">${esc(k.name)}</div></td>
            ${k.type.map((b, bit) => `<td style="text-align:center">
              <label class="switch" style="margin:auto"><input type="checkbox" ${b ? "checked" : ""} data-key="${i}" data-bit="${bit}" data-kind="type" /><i></i></label>
            </td>`).join("")}
            <td><div class="row" style="gap:6px;flex-wrap:wrap">
              ${flags.length ? flags.map((f, fi) => `<input type="number" min="0" max="255" class="mini-input mono" style="width:58px" value="${f}" data-key="${i}" data-flag="${fi}" data-kind="flag" />`).join("") : `<span class="muted small">—</span>`}
            </div></td>
          </tr>`;
        }).join("")}
        </tbody>
      </table>
    </div>
    ${filtered.length > shown.length ? `<div style="text-align:center;margin-top:16px"><button class="btn" data-act="key-more">加载更多（剩余 ${filtered.length - shown.length}）</button></div>` : ""}

    <div class="card" style="margin-top:16px">
      <div class="card-h"><div><h2>Key 尾部字段</h2><div class="sub">联动章节的收藏品阅读进度</div></div></div>
      ${bitRow("lanotaReadKeys（Lanota 收藏品）", "gameKey.lanotaReadKeys", 6)}
      ${state.save.gameKey._version >= 2 ? bitRow("camelliaReadKey（极星卫收藏品）", "gameKey.camelliaReadKey", 6) : ""}
      ${state.save.gameKey._version >= 3 ? `
      <div class="grid g2" style="margin-top:8px">
        <div class="field"><label>sideStory4BeginReadKey（支线四开场）</label>
          <input type="number" class="num" min="0" max="255" value="${state.save.gameKey.sideStory4BeginReadKey ?? 0}" data-bind="gameKey.sideStory4BeginReadKey" data-kind="int" /></div>
        <div class="field"><label>oldScoreClearedV390（旧谱成绩已清零）</label>
          <input type="number" class="num" min="0" max="255" value="${state.save.gameKey.oldScoreClearedV390 ?? 0}" data-bind="gameKey.oldScoreClearedV390" data-kind="int" /></div>
      </div>` : ""}
    </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：设置 / 资料 / JSON                                            */
  /* ------------------------------------------------------------------ */

  function toggleRow(label, desc, path) {
    const v = !!getPath(state.save, path);
    return `<div class="toggle-row">
      <div><div class="t">${label}</div><div class="d">${desc}</div></div>
      <label class="switch"><input type="checkbox" ${v ? "checked" : ""} data-bind="${path}" data-kind="bool" /><i></i></label>
    </div>`;
  }

  function slider(label, path, min, max, step, unit) {
    const v = Number(getPath(state.save, path) ?? 0);
    return `<div class="field" style="margin-bottom:14px">
      <div class="spread"><label>${label}</label><span class="mono small muted">${v.toFixed(2)}${unit || ""}</span></div>
      <input type="range" min="${min}" max="${max}" step="${step}" value="${v}" data-bind="${path}" data-kind="float" style="width:100%;accent-color:#8b5cf6" />
    </div>`;
  }

  function viewSettings() {
    const s = state.save.settings;
    return `<div class="grid g2">
      <div class="card">
        <div class="card-h"><div><h2>操作与显示</h2><div class="sub">游戏内「设置」页面的内容</div></div></div>
        ${toggleRow("多押辅助", "chordSupport", "settings.chordSupport")}
        ${toggleRow("FC / AP 指示器", "fcAPIndicator", "settings.fcAPIndicator")}
        ${toggleRow("打击音效", "enableHitSound", "settings.enableHitSound")}
        ${toggleRow("低分辨率模式", "lowResolutionMode", "settings.lowResolutionMode")}
        <div class="field" style="margin-top:16px">
          <label>设备名 deviceName</label>
          <input type="text" id="devname" value="${esc(s.deviceName || "")}" data-bind="settings.deviceName" data-kind="str" />
        </div>
      </div>
      <div class="card">
        <div class="card-h"><div><h2>音量与手感</h2><div class="sub">浮点数，保留原始精度</div></div></div>
        ${slider("背景亮度", "settings.bright", 0, 1, 0.01)}
        ${slider("音乐音量", "settings.musicVolume", 0, 1, 0.01)}
        ${slider("界面音效", "settings.effectVolume", 0, 1, 0.01)}
        ${slider("打击音效", "settings.hitSoundVolume", 0, 1, 0.01)}
        ${slider("谱面延迟", "settings.soundOffset", -0.2, 0.2, 0.005, " s")}
        ${slider("按键缩放", "settings.noteScale", 0.5, 2, 0.01)}
      </div>
    </div>
    ${viewMetaCard()}`;
  }

  // 曲库（定数表）在线更新：可一键从社区源获取最新，也可以手动填 URL / 本地路径。
  function viewMetaCard() {
    const m = state.meta || {};
    const where = m.source === "cache" ? "已导入" : "内置";
    const when = m.installed_at
      ? new Date(m.installed_at * 1000).toLocaleString()
      : "";
    return `<div class="card" style="margin-top:16px">
      <div class="card-h"><div>
        <h2>曲库（定数表）</h2>
        <div class="sub">当前：${where} ${m.rows ? m.rows + " 首" : ""}${when ? " · 导入于 " + esc(when) : ""}</div>
      </div></div>
      <div class="row" style="gap:10px;flex-wrap:wrap;align-items:center">
        <button class="btn" data-act="meta-latest">自动获取最新</button>
        <input type="text" id="metaurl" placeholder="可选：songs.csv / phi-plugin info.csv 地址或本地路径"
               style="flex:1;min-width:220px" />
        <button class="btn ghost" data-act="meta-update">导入</button>
        <button class="btn ghost" data-act="meta-reset"${m.source === "cache" ? "" : " disabled"}>退回内置</button>
      </div>
      <div class="hint" style="margin-top:10px">
        游戏加了新曲而这里查不到时，点「自动获取最新」从社区源（phi-plugin）拉一份最新定数表，
        也可以手动导入 songs.csv 或 phi-plugin 的 info.csv，不用重装。
        需要包含 <code>id, name, EZ, HD, IN, AT</code> 列；导入前会整份校验，有一行不对就拒绝。
        ${m.url ? "<br>上次导入来源：" + esc(m.url) : ""}
      </div>
    </div>`;
  }

  function viewProfile() {
    const u = state.save.user;
      return `<div class="grid g2">
      <div class="card">
        <div class="card-h"><div><h2>资料</h2><div class="sub">这些字段随云存档同步</div></div></div>
        <div class="toggle-row">
          <div><div class="t">显示玩家 ID</div><div class="d">showPlayerId</div></div>
          <label class="switch"><input type="checkbox" ${u.showPlayerId ? "checked" : ""} data-bind="user.showPlayerId" data-kind="bool" /><i></i></label>
        </div>
        <div class="field" style="margin-top:14px">
          <label>自我介绍 selfIntro</label>
          <input type="text" id="intro" value="${esc(u.selfIntro || "")}" data-bind="user.selfIntro" data-kind="str" />
        </div>
        <div class="field" style="margin-top:14px">
          <label>头像 avatar</label>
          <input type="text" id="avatar" value="${esc(u.avatar || "")}" data-bind="user.avatar" data-kind="str" placeholder="例如 Geopelia" />
        </div>
        <div class="field" style="margin-top:14px">
          <label>背景 background</label>
          <input type="text" id="bg" value="${esc(u.background || "")}" data-bind="user.background" data-kind="str" placeholder="留空表示默认" />
        </div>
      </div>
      <div class="card">
        <div class="card-h"><div><h2>说明</h2><div class="sub">改错的代价</div></div></div>
        <div class="hint" style="line-height:1.9">
          头像与背景是游戏内的资源名，填错通常只会显示为默认头像，不会导致存档损坏。<br /><br />
          签名支持 UTF-8 中文；长度上限由客户端处理，这里不做截断。<br /><br />
          导出后可以放回设备，或使用云端上传。上传前工具会自动下载一份原始备份。
        </div>
      </div>
    </div>`;
  }

  function viewJson() {
    const text = state.jsonDraft ?? JSON.stringify(state.save, null, 2);
    return `<div class="card">
      <div class="card-h">
        <div><h2>完整结构</h2><div class="sub">这就是写入存档的全部字段，可直接改完再应用</div></div>
        <div class="row"><button class="btn sm ghost" data-act="json-fmt">格式化</button>
        <button class="btn sm primary" data-act="json-apply">应用到内存</button></div>
      </div>
      <textarea class="json" id="jsonbox" spellcheck="false">${esc(text)}</textarea>
    </div>`;
  }

  /* ------------------------------------------------------------------ */
  /* 视图：改动预览                                                       */
  /* ------------------------------------------------------------------ */

  async function loadMetaStatus() {
    try {
      state.meta = await (await fetch("/api/meta/status")).json();
    } catch (e) {
      state.meta = null;
    }
  }

  // 曲库变了之后曲名、定数、RKS 都得重算，所以整份重新拉一遍
  async function refreshSongs() {
    const songs = await (await fetch("/api/songs")).json();
    state.songs = songs.songs;
    state.songMap = new Map(state.songs.map((s) => [s.id, s]));
    state.chapters = songs.chapters || [];
    state.diff = null;
  }

  async function loadDiff() {
    if (!state.sid) return;
    state.diffLoading = true;
    state.diff = null;
    if (state.view === "diff") render(false);
    try {
      const res = await api("/api/diff", { sid: state.sid, save: state.save });
      state.diff = await res.json();
    } catch (e) {
      state.diff = { error: e.message, total: 0, groups: [], rks: { before: 0, after: 0 } };
    }
    state.diffLoading = false;
    if (state.view === "diff") render(false);
  }

  function viewDiff() {
    if (state.diffLoading) {
      return `<div class="card"><div class="sub">正在比对当前存档与原始文件……</div></div>`;
    }
    if (!state.diff) {
      return `<div class="card"><div class="sub">还没有比对结果，稍等或点「重新比对」。</div></div>`;
    }
    if (state.diff.error) {
      return `<div class="card"><div class="sub">比对失败：${esc(state.diff.error)}</div></div>`;
    }

    const d = state.diff;
    const head = `
      <div class="card tight" style="margin-bottom:16px">
        <div class="row" style="gap:14px;flex-wrap:wrap;align-items:baseline">
          <span class="small ${d.total ? "" : "muted"}">
            ${d.total ? `共 <b class="mono accent">${d.total}</b> 处改动` : "没有改动"}
          </span>
          <span class="small muted">·</span>
          <span class="small muted">RKS
            <b class="mono">${d.rks.before.toFixed(4)}</b> →
            <b class="mono ${d.rks.after > d.rks.before ? "up" : d.rks.after < d.rks.before ? "down" : ""}">${d.rks.after.toFixed(4)}</b>
          </span>
          <div style="flex:1"></div>
          <button class="btn sm ghost" data-act="diff-reload">重新比对</button>
        </div>
      </div>`;

    if (!d.total) {
      return head + `
        <div class="card">
          <div class="sub">当前存档与打开时的原始文件完全一致。改点什么再回来看，这里会逐项列出「旧值 → 新值」。</div>
        </div>`;
    }

    const groups = d.groups.map((g) => `
      <div class="card" style="margin-bottom:14px">
        <div class="card-h">
          <div><h2>${esc(g.title)}</h2><div class="sub">${g.items.length} 项</div></div>
        </div>
        <div class="difflist">
          ${g.items.map((i) => `
            <div class="diffrow">
              <span class="dlabel">${esc(i.label)}</span>
              <span class="dold mono">${esc(i.before)}</span>
              <span class="darrow">→</span>
              <span class="dnew mono">${esc(i.after)}</span>
            </div>`).join("")}
        </div>
      </div>`).join("");

    return head + groups;
  }

  const VIEWS = {
    overview: viewOverview,
    story: viewStory,
    chapters: viewChapters,
    records: viewRecords,
    resources: viewResources,
    keys: viewKeys,
    settings: viewSettings,
    profile: viewProfile,
    json: viewJson,
    diff: viewDiff,
  };

  /* ------------------------------------------------------------------ */
  /* 事件                                                                */
  /* ------------------------------------------------------------------ */

  const handlers = {
    pick() {
      if (state.mobile) {
        toast("移动端请用云存档：输入 sessionToken 获取", "bad");
        openCloudModal();
        return;
      }
      const inp = document.createElement("input");
      inp.type = "file";
      inp.accept = ".dat,.zip,.save,application/zip,application/octet-stream";
      inp.onchange = () => inp.files[0] && openFile(inp.files[0]);
      inp.click();
    },
    nav(el, arg) {
      if (!state.save) return;
      state.view = arg;
      state.jsonDraft = null;
      if (arg === "diff") {
        loadDiff();          // 内部会先渲染「正在比对」
      } else {
        render();
      }
      $("#view").scrollTop = 0;
    },
    "diff-reload"() { loadDiff(); },
    async "meta-latest"() {
      const btn = document.querySelector('[data-act="meta-latest"]');
      if (btn) { btn.disabled = true; btn.textContent = "获取中…"; }
      try {
        const r = await (await api("/api/meta/update", {})).json();
        state.meta = r.status;
        await refreshSongs();
        const extra = r.added ? `（新增 ${r.added} 首）` : "";
        toast(`已获取最新曲库：${r.rows} 首${extra}`, "ok");
        render();
      } catch (e) {
        toast("自动获取失败：" + e.message, "bad");
        if (btn) { btn.disabled = false; btn.textContent = "自动获取最新"; }
      }
    },
    async "meta-update"() {
      const inp = $("#metaurl");
      const url = (inp && inp.value || "").trim();
      if (!url) { toast("先填曲库地址或本地文件路径，或直接点「自动获取最新」", "bad"); return; }
      const btn = document.querySelector('[data-act="meta-update"]');
      if (btn) { btn.disabled = true; btn.textContent = "导入中…"; }
      try {
        const r = await (await api("/api/meta/update", { url })).json();
        state.meta = r.status;
        await refreshSongs();
        toast(`已导入 ${r.rows} 首曲目`, "ok");
        render();
      } catch (e) {
        toast("导入失败：" + e.message, "bad");
        if (btn) { btn.disabled = false; btn.textContent = "导入"; }
      }
    },
    async "meta-reset"() {
      try {
        const r = await (await api("/api/meta/reset", {})).json();
        state.meta = r.status;
        await refreshSongs();
        toast(r.removed ? "已退回内置曲库" : "本来就在用内置曲库", "ok");
        render();
      } catch (e) {
        toast("回退失败：" + e.message, "bad");
      }
    },
    undo() { undo(); },
    redo() { redo(); },
    export: exportSave,
    backup: downloadOriginal,
    step(el, arg) {
      const [ch, idx] = arg.split(":");
      const i = Number(idx);
      const p = P();
      if (ch === "ch8") return setCh8Step(i);
      if (ch === "ch9") {
        p.chapter9UnlockBegin = i >= 0;
        if (i < 1) {
          p.chapter9SecretPassword = "0";
          p.chapter9SecretChallengeLifeTier = 0;
          p.chapter9SecretChallengeSelectedLifeTier = 0;
        } else if (!p.chapter9SecretPassword || p.chapter9SecretPassword === "0") {
          const el = document.getElementById("c9pass");
          toast("请先在下方填入你在游戏内解出的密码");
          el?.focus();
          return;
        }
        touch(); render(); return;
      }
      if (ch === "ch9p2") {
        const flags = ["chapter9Phase2Begin", "c9BaselineChallengeReached", "chapter9Phase2Passed"];
        flags.forEach((f, k) => { p[f] = k <= i; });
        if (i >= 1) p.chapter9Phase2Begin = true;
        p.chapter9Phase2Step = i >= 1 ? 4 : 0;
        touch(); render(); return;
      }
    },
    chip(el, arg) {
      const [ch, idx] = arg.split(":");
      const i = Number(idx);
      const p = P();
      const map = { ch8: ["chapter8SongUnlocked", "chapter8UnlockBegin"], ch9: ["chapter9SongUnlocked", "chapter9UnlockBegin"], ch9p2: ["chapter9Phase2SongUnlocked", "chapter9Phase2Begin"] };
      const [key, entry] = map[ch];
      const cur = p[key] || 0;
      const next = cur ^ (1 << i);
      p[key] = next;
      if (next && !p[entry]) {
        if (ch === "ch8" && !p.chapter8UnlockBegin) toast("已同时打开第八章入场");
        if (ch === "ch9" && !p.chapter9UnlockBegin) toast("已同时打开第九章入场");
        if (ch === "ch9p2" && !p.chapter9Phase2Begin) toast("已同时打开里层入场");
        p[entry] = true;
      }
      touch(); render();
    },
    diff(el, arg) { state.rec.diff = arg; render(false); },
    recq() {},
    recsort() {},
    reconly() {},
    "rec-clear"(el) {
      const row = findRow(el.dataset.key);
      const d = el.dataset.diff;
      if (!row?.r?.levels?.[d]) return;
      const r = row.r;
      delete r.levels[d];
      r.unlock &= ~(1 << DIFFS.indexOf(d));
      r.fc &= ~(1 << DIFFS.indexOf(d));
      touch(); render(false);
    },
    "rec-add"(el) {
      const row = findRow(el.dataset.key);
      if (!row) return;
      const d = el.dataset.diff;
      const r = ensureRecord(row);
      r.levels[d] = { score: 0, acc: 0 };
      r.unlock |= 1 << DIFFS.indexOf(d);
      touch(); render(false);
    },
    bulk() {
      const rows = targetRows();
      if (!rows.length) return toast(state.rec.sel.size ? "没有勾选任何曲目" : "筛选结果为空");
      const s = $("#bs").value, a = $("#ba").value;
      if (s === "" && a === "") return toast("请先填写分数或 ACC");
      for (const row of rows) {
        const d = state.rec.diff;
        const r = ensureRecord(row);
        if (!r.levels[d]) { r.levels[d] = { score: 0, acc: 0 }; r.unlock |= 1 << DIFFS.indexOf(d); }
        if (s !== "") r.levels[d].score = clamp(Number(s), 0, 1000000);
        if (a !== "") r.levels[d].acc = clamp(Number(a), 0, 100);
      }
      touch(); render(false); toast(`已修改${targetLabel(rows.length)}`, "ok");
    },
    "bulk-phi"() {
      const rows = targetRows();
      if (!rows.length) return toast(state.rec.sel.size ? "没有勾选任何曲目" : "筛选结果为空");
      for (const row of rows) {
        const d = state.rec.diff;
        const r = ensureRecord(row);
        r.levels[d] = { score: 1000000, acc: 100 };
        r.unlock |= 1 << DIFFS.indexOf(d);
        r.fc |= 1 << DIFFS.indexOf(d);
      }
      touch(); render(false); toast(`已把${targetLabel(rows.length)}设为 Φ`, "ok");
    },
    "bulk-clear"() {
      const rows = targetRows();
      if (!rows.length) return toast(state.rec.sel.size ? "没有勾选任何曲目" : "筛选结果为空");
      if (!confirm(`清除${targetLabel(rows.length)}的 ${state.rec.diff} 成绩？`)) return;
      for (const row of rows) {
        const r = row.r;
        if (!r?.levels?.[state.rec.diff]) continue;
        const d = state.rec.diff;
        delete r.levels[d];
        r.unlock &= ~(1 << DIFFS.indexOf(d));
        r.fc &= ~(1 << DIFFS.indexOf(d));
      }
      touch(); render(false);
    },
    "sel-all"() {
      for (const { key } of filteredRows()) state.rec.sel.add(key);
      syncSelRows();
      toast(`已勾选 ${state.rec.sel.size} 条`, "ok");
    },
    "sel-none"() {
      state.rec.sel.clear();
      syncSelRows();
    },
    async "csv-export"() {
      if (state.mobile) return toast("移动端不支持保存到本地文件", "bad");
      try {
        const res = await api("/api/records/export", { sid: state.sid, save: state.save });
        download(await res.blob(), "records.csv");
        toast("已导出成绩表 CSV", "ok");
      } catch (e) {
        toast(e.message, "bad");
      }
    },
    "csv-import"() {
      if (state.mobile) return toast("移动端不支持选择本地 CSV 文件", "bad");
      const inp = document.createElement("input");
      inp.type = "file";
      inp.accept = ".csv,text/csv";
      inp.onchange = async () => {
        const f = inp.files[0];
        if (!f) return;
        try {
          const text = await f.text();
          const res = await api("/api/records/import", { sid: state.sid, save: state.save, csv: text });
          const data = await res.json();
          state.save = data.save;
          touch(); render(false);
          const bad = (data.errors || []).length;
          toast(`已更新 ${data.updated} 首` + (bad ? `，${bad} 行没导入` : ""), bad ? "" : "ok");
          if (bad) console.warn("CSV 导入问题：", data.errors);
        } catch (e) {
          toast(e.message, "bad");
        }
      };
      inp.click();
    },
    bit(el, arg) {
      const [path, count, idx] = arg.split(":");
      const v = getPath(state.save, path) || 0;
      setPath(state.save, path, v ^ (1 << Number(idx)));
      touch(); render(false);
    },
    "money-max"() {
      P().money = [32767, 32767, 32767, 32767, 32767];
      touch(); render(false);
    },
    rank() {
      const lv = Number($("#rankLv").value);
      const num = Number($("#rankNum").value) || 0;
      P().challengeModeRank = lv * 100 + clamp(num, 0, 99);
      touch(); render(false);
    },
    "rank-num"() {
      const lv = Number($("#rankLv").value) || 1;
      const num = clamp(Number($("#rankNum").value) || 0, 0, 99);
      P().challengeModeRank = lv * 100 + num;
      touch(); render(false);
    },
    "key-all"(el, bit) {
      const b = Number(bit);
      const list = state.save.gameKey.keyList;
      const allOn = list.every((k) => k.type[b]);
      for (const k of list) {
        k.flags = k.flags || [];
        k.type[b] = allOn ? 0 : 1;
        const need = k.type.reduce((a, c) => a + (c ? 1 : 0), 0);
        k.flags = k.flags.slice(0, need);
        while (k.flags.length < need) k.flags.push(1);
      }
      touch(); render(false);
      toast(`${KEY_TYPE_LABELS[b]}：已${allOn ? "关闭" : "开启"}全部`, "ok");
    },
    "key-more"() { state.keys.limit += 160; render(false); },
    "json-fmt"() {
      const t = $("#jsonbox").value;
      try { state.jsonDraft = JSON.stringify(JSON.parse(t), null, 2); render(false); toast("已格式化", "ok"); }
      catch (e) { toast("JSON 语法错误：" + e.message, "bad"); }
    },
    "json-apply"() {
      try {
        const obj = JSON.parse($("#jsonbox").value);
        if (!obj.gameProgress || !obj.gameRecord || !obj.gameKey) throw new Error("缺少必要条目");
        state.save = obj;
        state.jsonDraft = null;
        touch(); render(false);
        toast("已应用到内存，导出后才会写入文件", "ok");
      } catch (e) { toast("无法应用：" + e.message, "bad"); }
    },
    quick(el, arg) {
      const p = P();
      if (arg === "ch8") { setCh8Step(2); toast("第八章已设为通关"); }
      if (arg === "ch9") {
        if (!p.chapter8Passed && !confirm("第八章尚未通关，第九章进度可能不被游戏识别。仍要继续？")) return;
        p.chapter9UnlockBegin = true;
        p.chapter9SongUnlocked = 63;
        p.chapter9SecretChallengeLifeTier = 4;
        if (!p.chapter9SecretPassword) p.chapter9SecretPassword = "0";
        touch(); render(false); toast("第九章表层已解锁", "ok");
      }
      if (arg === "ch9p2") {
        if (!p.chapter9UnlockBegin && !confirm("第九章表层尚未入场，仍要写入里层进度？")) return;
        p.chapter9Phase2Begin = true;
        p.chapter9Phase2SongUnlocked = 63;
        p.chapter9Phase2Step = 4;
        p.c9BaselineChallengeReached = true;
        touch(); render(false); toast("第九章里层已解锁", "ok");
      }
      if (arg === "unlock-songs") { handlers["key-all"](el, "1"); }
      if (arg === "unlock-ill") { handlers["key-all"](el, "3"); }
      if (arg === "reset-ch89") {
        if (!confirm("将第八章回退到「仅入场」，并清空第九章？")) return;
        p.chapter8UnlockBegin = true;
        p.chapter8UnlockSecondPhase = false;
        p.chapter8Passed = false;
        p.chapter8SongUnlocked = 0;
        clearChapter9();
        touch(); render(false);
      }
    },
    "ch-ex"() { state.chEx = !state.chEx; render(); },
    "unlock-ch"(el, arg) {
      const rule = CH_RULES[arg];
      if (!rule || !rule.action) return toast("该章节无需手动解锁");
      rule.action();
      touch();
      render();
      const c = chList().find((x) => x.code === arg);
      toast(`${c ? c.name : arg} 已解锁`, "ok");
    },
    "unlock-all"() {
      if (!confirm("将补齐解锁链所需的 A 级成绩，并把第八章、第九章的曲目全部打开。\n\n会向 gameRecord 写入部分成绩（仅补齐，不覆盖更高记录），确定继续？")) return;
      unlockAllChapters();
      touch();
      render();
      toast("已解锁全部章节", "ok");
    },
    "fix-all"() {
      const before = checkIssues().length;
      if (!before) return toast("没有需要修复的项");
      normalizeSave();
      touch(); render(false);
      const after = checkIssues().length;
      toast(after ? `已修复 ${before - after} 项，仍有 ${after} 项需手工处理` : `已修复 ${before} 项`, "ok");
    },
    "cloud-open": openCloudModal,
    upload: openUploadConfirm,
  };

  function clamp(v, a, b) { return Math.min(b, Math.max(a, Number.isFinite(v) ? v : a)); }

  /** 按固定顺序把存档收敛到自洽状态 */
  function normalizeSave() {
    const p = P();
    // 1. 数值范围
    for (const r of state.save.gameRecord.records) {
      for (const d of DIFFS) {
        const lv = r.levels?.[d];
        if (!lv) continue;
        lv.score = clamp(Math.round(lv.score) || 0, 0, 1000000);
        lv.acc = clamp(lv.acc || 0, 0, 100);
      }
    }
    if (p._version >= 5) {
      p.chapter9SecretChallengeLifeTier = clamp(p.chapter9SecretChallengeLifeTier || 0, 0, 4);
      p.chapter9SecretChallengeSelectedLifeTier = clamp(p.chapter9SecretChallengeSelectedLifeTier || 0, 0, p.chapter9SecretChallengeLifeTier);
    }
    if (p._version >= 6) p.chapter9Phase2Step = clamp(p.chapter9Phase2Step || 0, 0, 4);

    // 2. 第八章前置补齐
    if (p._version >= 3) {
      if (p.chapter8UnlockSecondPhase) p.chapter8UnlockBegin = true;
      if (p.chapter8Passed) p.chapter8UnlockSecondPhase = true;
    }

    // 3. 八章未通关 → 清空第九章（第九章完全依赖第八章通关）
    if (p._version >= 5 && chapter9Active() && !p.chapter8Passed) clearChapter9();

    // 4. 第九章有子状态但没入场 → 补入场（此时八章已过关）
    if (p._version >= 5 && !p.chapter9UnlockBegin) {
      const sub = p.chapter9SongUnlocked || p.chapter9Phase2Begin || p.chapter9Phase2SongUnlocked ||
        p.chapter9Phase2Step || p.chapter9Phase2Passed || p.c9BaselineChallengeReached;
      if (sub) p.chapter9UnlockBegin = true;
    }
  }

  function currentFilteredRecords() {
    return filteredRows();
  }

  /** 勾选了的曲目（不受筛选影响，勾了就一定算）。 */
  function selectedRows() {
    return allRows().filter((row) => state.rec.sel.has(row.key));
  }

  /** 批量操作的目标：有勾选就只动勾选的（同样只保留当前难度存在的曲目），没勾选才退回筛选结果。 */
  function targetRows() {
    const diff = state.rec.diff;
    if (state.rec.sel.size) {
      return selectedRows().filter((row) => rowHasDiff(row, diff));
    }
    return filteredRows();
  }

  function targetLabel(n) {
    return state.rec.sel.size ? `选中的 ${n} 条` : `筛选结果 ${n} 条`;
  }

  /** 勾选状态变化后原地刷新表头与行高亮，不整表重绘（否则会丢输入焦点）。 */
  function syncSelRows() {
    for (const box of document.querySelectorAll("#view [data-sel]")) {
      const key = box.dataset.sel;
      box.checked = state.rec.sel.has(key);
      const tr = box.closest("tr");
      if (tr) tr.classList.toggle("row-sel", box.checked);
    }
    syncSelHead();
  }

  function syncSelHead() {
    const visible = currentFilteredRecords().map(({ key }) => key);
    const nVis = visible.filter((key) => state.rec.sel.has(key)).length;
    const n = state.rec.sel.size;

    const head = document.querySelector("#view [data-sel-all]");
    if (head) {
      head.checked = visible.length > 0 && nVis === visible.length;
      head.indeterminate = nVis > 0 && nVis < visible.length;
    }

    const hint = $("#selhint");
    if (hint) {
      hint.className = "small" + (n ? "" : " muted");
      hint.innerHTML = n
        ? `已选 <b class="mono accent">${n}</b> 条，批量操作只作用于选中项`
        : `未选，作用于当前筛选结果 <b class="mono">${visible.length}</b> 条`;
    }

    const noneBtn = document.querySelector('#view [data-act="sel-none"]');
    if (noneBtn) noneBtn.disabled = n === 0;
  }

  /* ---------------- 输入绑定 ---------------- */

  document.addEventListener("change", (e) => {
    const el = e.target;
    if (!state.save) return;
    beginGesture();
    if (el.dataset.act === "reconly") { state.rec.only = el.checked; render(false); return; }

    // 成绩表勾选：只改内存集合，原地刷新，不重绘整表
    if (el.dataset.selAll !== undefined) {
      const visible = currentFilteredRecords().map(({ key }) => key);
      const allOn = visible.length > 0 && visible.every((key) => state.rec.sel.has(key));
      for (const key of visible) {
        if (allOn) state.rec.sel.delete(key);
        else state.rec.sel.add(key);
      }
      syncSelRows();
      return;
    }
    if (el.dataset.sel !== undefined) {
      const key = el.dataset.sel;
      if (el.checked) state.rec.sel.add(key);
      else state.rec.sel.delete(key);
      el.closest("tr")?.classList.toggle("row-sel", el.checked);
      syncSelHead();
      return;
    }

    // 批量填充的输入值：存进 state，重绘后不丢
    if (el.id === "bs") { state.rec.bs = el.value; return; }
    if (el.id === "ba") { state.rec.ba = el.value; return; }

    // 剧情 / 资源 / 设置等普通字段
    if (el.dataset.bind) {
      const path = el.dataset.bind;
      const kind = el.dataset.kind;
      let v = el.type === "checkbox" ? el.checked : el.value;
      if (kind === "int") {
        const hi = Number(el.max || (path.includes("money") ? 32767 : 65535));
        v = clamp(Math.round(Number(v)), Number(el.min || 0), hi);
        el.value = v;
      }
      if (kind === "float") v = Number(v);
      if (kind === "str") v = String(v);
      setPath(state.save, path, v);
      touch();
      if (el.type === "range" || el.tagName === "SELECT" ||
          path.includes("chapter9SecretChallengeSelectedLifeTier") || path.includes("chapter9Phase2Step")) render(false);
      return;
    }

    // 成绩
    if (el.dataset.rec) {
      const i = Number(el.dataset.rec);
      const d = el.dataset.diff;
      const field = el.dataset.field;
      const r = state.save.gameRecord.records[i];
      if (!r.levels[d]) r.levels[d] = { score: 0, acc: 0 };
      const lv = r.levels[d];
      const bit = 1 << DIFFS.indexOf(d);
      if (field === "score") lv.score = clamp(Math.round(Number(el.value)), 0, 1000000);
      else if (field === "acc") lv.acc = clamp(Number(el.value), 0, 100);
      else if (field === "fc") {
        if (el.checked) r.fc |= bit; else r.fc &= ~bit;
      }
      r.unlock |= bit;
      touch();
      if (field !== "fc") render(false);
      return;
    }

    // Key
    if (el.dataset.key) {
      const i = Number(el.dataset.key);
      const k = state.save.gameKey.keyList[i];
      if (el.dataset.kind === "type") {
        const b = Number(el.dataset.bit);
        k.type[b] = el.checked ? 1 : 0;
        const need = k.type.reduce((a, c) => a + (c ? 1 : 0), 0);
        k.flags = k.flags.slice(0, need);
        while (k.flags.length < need) k.flags.push(1);
      } else {
        const fi = Number(el.dataset.flag);
        k.flags[fi] = clamp(Number(el.value), 0, 255);
      }
      touch(); render(false);
      return;
    }
  });

  document.addEventListener("input", (e) => {
    const el = e.target;
    if (el.id === "recq") {
      state.rec.q = el.value;
      debounce(() => render(), 220)();
    } else if (el.id === "keyq") {
      state.keys.q = el.value;
      state.keys.limit = 80;
      debounce(() => render(), 220)();
    } else if (el.id === "jsonbox") {
      state.jsonDraft = el.value;
    }
  });

  document.addEventListener("click", (e) => {
    const el = e.target.closest("[data-act]");
    if (!el) return;
    const act = el.dataset.act;
    if (["recq", "keyq", "recsort", "rank"].includes(act)) return;
    if (el.tagName === "INPUT" || el.tagName === "SELECT" || el.tagName === "TEXTAREA") return;
    if (act === "reconly") { state.rec.only = el.checked; return render(false); }
    const fn = handlers[act];
    if (fn) { e.preventDefault(); beginGesture(); fn(el, el.dataset.arg, e); }
  });

  // 下拉框走 change 而不是 click
  document.addEventListener("change", (e) => {
    const el = e.target;
    if (el.dataset.act === "recsort") { state.rec.sort = el.value; render(false); }
    if (el.dataset.act === "rank") { handlers.rank(); }
  });

  let _t = null;
  function debounce(fn, ms) { return function () { clearTimeout(_t); _t = setTimeout(fn, ms); }; }

  /* ---------------- 拖放 ---------------- */

  document.addEventListener("dragover", (e) => {
    e.preventDefault();
    const d = $("#drop");
    if (d) d.classList.add("hover");
  });
  document.addEventListener("dragleave", (e) => {
    const d = $("#drop");
    if (d && e.relatedTarget === null) d.classList.remove("hover");
  });
  document.addEventListener("drop", (e) => {
    e.preventDefault();
    $("#drop")?.classList.remove("hover");
    const f = e.dataTransfer?.files?.[0];
    if (f) openFile(f);
  });

  document.addEventListener("keydown", (e) => {
    const ctrl = e.ctrlKey || e.metaKey;
    if (ctrl && e.key === "s") {
      e.preventDefault();
      if (state.save) exportSave();
      return;
    }
    // 输入框里的 Ctrl+Z 留给浏览器做文本撤销
    const tag = (e.target && e.target.tagName) || "";
    if (["INPUT", "TEXTAREA", "SELECT"].includes(tag)) return;
    if (!ctrl || !state.save) return;

    const k = e.key.toLowerCase();
    if (k === "z" && !e.shiftKey) { e.preventDefault(); undo(); }
    else if ((k === "z" && e.shiftKey) || k === "y") { e.preventDefault(); redo(); }
  });

  /* ---------------- 云存档 ---------------- */

  // TapTap 设备码登录的轮询状态（弹窗关闭或重新发起时清掉）
  let cloudLogin = null;

  function stopCloudLogin() {
    if (cloudLogin && cloudLogin.timer) clearTimeout(cloudLogin.timer);
    cloudLogin = null;
  }

  function openCloudModal() {
    stopCloudLogin();
    showModal(`
      <h3>连接云存档</h3>
      <div class="hint">使用 TapTap / LeanCloud 的 sessionToken。它相当于账号凭证，只会在本机使用，不会被保存。</div>
      <div class="body">
        <div class="field"><label>sessionToken</label>
          <input type="password" id="mtoken" class="mono" placeholder="r:xxxxxxxx…" style="width:100%" /></div>
        <label class="row small" style="gap:8px"><input type="checkbox" id="mintl" /> 国际服账号</label>
        ${state.mobile ? "" : `
        <div class="hint">不想手动抓 token？点「TapTap 登录获取」，会打开浏览器完成授权，成功后自动填好 sessionToken 并下载云存档。</div>
        <div id="mlogin"></div>`}
        <div class="hint" id="mstatus"></div>
      </div>
      <div class="foot">
        <button class="btn ghost" data-act="modal-close">取消</button>
        ${state.mobile ? "" : `<button class="btn" id="mloginbtn" data-act="taptap-login">TapTap 登录获取</button>`}
        <button class="btn primary" data-act="cloud-connect">连接并下载</button>
      </div>`);
  }

  async function cloudLoginStart() {
    const intl = $("#mintl").checked;
    const btn = $("#mloginbtn");
    const st = $("#mstatus");
    stopCloudLogin();
    if (btn) { btn.disabled = true; btn.textContent = "正在获取授权码…"; }
    if (st) st.textContent = "";
    try {
      const res = await api("/api/taptap/start", { intl, open: true });
      const data = await res.json();
      cloudLogin = {
        flow: data.flow,
        interval: Math.max(2, Number(data.interval) || 2),
        started: Date.now(),
      };
      if (btn) { btn.disabled = false; btn.textContent = "重新获取授权码"; }
      renderCloudLogin(data);
      scheduleCloudLoginPoll();
    } catch (e) {
      if (btn) { btn.disabled = false; btn.textContent = "TapTap 登录获取"; }
      if (st) st.textContent = e.message;
      toast(e.message, "bad");
    }
  }

  function renderCloudLogin(data) {
    const box = $("#mlogin");
    if (!box) return;
    box.innerHTML = `
      <div class="tap-login">
        <div class="hint">1. 在打开的授权页里输入下面的授权码（或直接用手机扫码）<br>2. 登录你的 TapTap 账号并点确认，这里会自动继续</div>
        <div class="tap-code mono">${esc(data.user_code || "")}</div>
        <div class="row" style="gap:8px;flex-wrap:wrap">
          <a class="btn sm" href="${esc(data.qr_url || data.verify_url || "#")}" target="_blank" rel="noopener">打开授权页面</a>
          <span class="hint" id="mtapstate">等待授权中…</span>
        </div>
      </div>`;
  }

  function scheduleCloudLoginPoll() {
    if (!cloudLogin) return;
    cloudLogin.timer = setTimeout(cloudLoginPoll, cloudLogin.interval * 1000);
  }

  async function cloudLoginPoll() {
    const cur = cloudLogin;
    if (!cur) return;
    const st = $("#mstatus");
    const stateEl = $("#mtapstate");
    try {
      const res = await api("/api/taptap/poll", { flow: cur.flow });
      const data = await res.json();
      if (cloudLogin !== cur) return; // 弹窗已关或重新发起
      if (data.interval) cur.interval = Math.max(2, Number(data.interval) || cur.interval);
      if (data.status === "ok") {
        stopCloudLogin();
        const input = $("#mtoken");
        if (input) input.value = data.token;
        const name = data.nickname || "TapTap 账号";
        if (st) st.textContent = `已登录：${name}，正在下载云存档…`;
        toast(`TapTap 登录成功：${name}`, "ok");
        await cloudConnect();
        return;
      }
      if (["expired", "denied", "error"].includes(data.status)) {
        stopCloudLogin();
        const msg = data.message || "授权失败";
        if (stateEl) stateEl.textContent = msg;
        if (st) st.textContent = msg;
        const btn = $("#mloginbtn");
        if (btn) { btn.disabled = false; btn.textContent = "重新登录"; }
        toast(msg, "bad");
        return;
      }
      const waited = Math.round((Date.now() - cur.started) / 1000);
      const note = data.status === "waiting" ? "已打开授权页，等你点确认…" : "等待授权中…";
      if (stateEl) stateEl.textContent = `${note} ${waited}s`;
      scheduleCloudLoginPoll();
    } catch (e) {
      if (cloudLogin !== cur) return;
      // fetch 本身的网络抖动（TypeError）继续重试；服务端明确报错（会话失效等）就停下
      if (e instanceof TypeError) {
        if (stateEl) stateEl.textContent = "网络抖动，重试中…";
        scheduleCloudLoginPoll();
        return;
      }
      stopCloudLogin();
      const msg = e.message || "登录失败";
      if (stateEl) stateEl.textContent = msg;
      if (st) st.textContent = msg;
      const btn = $("#mloginbtn");
      if (btn) { btn.disabled = false; btn.textContent = "重新登录"; }
      toast(msg, "bad");
    }
  }

  async function cloudConnect() {
    const token = $("#mtoken").value.trim();
    const intl = $("#mintl").checked;
    if (!token) return toast("请填写 sessionToken", "bad");
    const st = $("#mstatus");
    st.textContent = "正在连接…";
    try {
      const res = await api("/api/cloud/fetch", { token, intl });
      const data = await res.json();
      if (state.save && state.dirty) {
        if (!confirm("当前有未导出的修改，载入云端存档会将其丢弃。继续？")) { st.textContent = ""; return; }
      }
      state.cloud = { token, intl };
      adopt(data);
      closeModal();
      toast("已载入云端存档：" + (data.profile?.nickname || ""), "ok");
    } catch (e) {
      st.textContent = e.message;
      toast(e.message, "bad");
    }
  }

  function openUploadConfirm() {
    const p = P();
    showModal(`
      <h3>上传到云端</h3>
      <div class="hint">会把当前内存中的存档打包上传，并更新云端 summary（RKS / 课题分 / 通关统计）。
      上传过程中会先回读校验 MD5，校验不通过会中止，不会切换云存档指针。</div>
      <div class="body">
        <div class="kv">
          <div class="k">账号</div><div class="v">${esc(state.profile?.nickname || "")}</div>
          <div class="k">当前 RKS</div><div class="v">${computeRks().toFixed(4)}</div>
          <div class="k">课题分</div><div class="v">${p.challengeModeRank || 0}</div>
        </div>
        <div class="hint" style="color:#fcd34d">覆盖云端后无法撤销。建议先点「原始备份」保存一份本地副本。</div>
      </div>
      <div class="foot">
        <button class="btn ghost" data-act="modal-close">取消</button>
        <button class="btn" data-act="backup">先备份</button>
        <button class="btn primary" data-act="cloud-upload">确认上传</button>
      </div>`);
  }

  async function cloudUpload() {
    closeModal();
    toast("正在上传…");
    try {
      const res = await api("/api/cloud/upload", { sid: state.sid, save: state.save });
      const data = await res.json();
      toast(`上传成功 · 校验通过 · objectId ${data.saveObjectId}`, "ok");
    } catch (e) {
      toast(e.message, "bad");
    }
  }

  /* ---------------- 弹窗 ---------------- */

  function showModal(html) {
    $("#modal-root").innerHTML = `<div class="mask" data-act="modal-mask"><div class="card modal">${html}</div></div>`;
  }
  function closeModal() { stopCloudLogin(); $("#modal-root").innerHTML = ""; }

  handlers["modal-close"] = closeModal;
  handlers["modal-mask"] = (el, arg, e) => { if (e.target === el) closeModal(); };
  handlers["cloud-connect"] = cloudConnect;
  handlers["cloud-upload"] = cloudUpload;
  handlers["taptap-login"] = cloudLoginStart;

  /* ---------------- 启动 ---------------- */

  window.addEventListener("beforeunload", (e) => {
    if (state.dirty) {
      e.preventDefault();
      e.returnValue = "";
    }
  });

  (async function boot() {
    try {
      const cfg = await (await fetch("/api/config")).json();
      state.token = cfg.token;
      state.mobile = !!cfg.mobile;
      $("#verline").textContent = "v" + cfg.version;
    } catch (e) {
      toast("无法连接本地服务", "bad");
    }
    const songs = await (await fetch("/api/songs")).json();
    state.songs = songs.songs;
    state.songMap = new Map(state.songs.map((s) => [s.id, s]));
    state.chapters = songs.chapters || [];
    await loadMetaStatus();
    render();
  })();
})();
