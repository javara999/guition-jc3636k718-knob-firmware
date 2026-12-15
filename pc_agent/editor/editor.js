// Settings editor for desk_agent config.json. Plain JS; talks to the host through `api`
// (pywebview js_api today; the same calls can be provided by the Rust host later).
"use strict";

let api = null;            // window.pywebview.api
let cfg = null;            // config object being edited (unknown fields are kept as-is)
let info = {};             // glyphs, defaults, limits from the host
let curSet = 0;            // set shown in the main panel
let curSlot = 0;           // slot shown selected in the preview
let dirty = false;
let iconTarget = null;     // slot object the icon dialog edits

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...kids) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(props)) {
    if (k === "class") e.className = v;
    else if (k === "text") e.textContent = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else e.setAttribute(k, v);
  }
  for (const c of kids) if (c != null) e.append(c);
  return e;
};
const glyph = (code) => {
  const n = parseInt(code || "", 16);
  return Number.isFinite(n) ? String.fromCodePoint(n) : "";
};

// common icons; their names are "fav.<code>" in the language file
const FAV = ["E7A7", "E7A6", "E8C8", "E77F", "E8C6", "E74E", "E722", "E721", "E8DD", "E8D2",
  "E710", "E738", "E74D", "E71C", "E790", "E713", "E720", "E74F", "E768", "E72B",
  "E72A", "E8A7", "E7C3", "E8A5", "E70F", "E77B", "E715", "E787", "E8B3", "E8E4",
  "E8E3", "E8E2", "E70E", "E70D", "E8A9"];

// ---------- text (lang/<code>.json via the host) ----------
let S = {};                // key -> text for the current language
let langInfo = { lang: "en", languages: [], windows_lang: "" };
// {word} filled from vals; a missing key shows the key itself. Result goes to textContent / attributes only.
function T(key, vals) {
  const text = Object.prototype.hasOwnProperty.call(S, key) ? S[key] : key;
  if (!vals) return text;
  return text.replace(/\{(\w+)\}/g, (m, w) => (Object.prototype.hasOwnProperty.call(vals, w) ? String(vals[w]) : m));
}
function applyStrings(r) {
  S = r.strings || {};
  langInfo = { lang: r.lang, languages: r.languages || [], windows_lang: r.windows_lang || "" };
  document.documentElement.lang = r.lang || "en";
  document.title = T("editor.title");
  document.querySelectorAll("[data-i18n]").forEach((e) => (e.textContent = T(e.dataset.i18n)));
  document.querySelectorAll("[data-i18n-title]").forEach((e) => (e.title = T(e.dataset.i18nTitle)));
  document.querySelectorAll("[data-i18n-placeholder]").forEach((e) => (e.placeholder = T(e.dataset.i18nPlaceholder)));
}
function renderLang() {
  const sel = $("g-lang");
  const cur = cfg.language || "auto";
  const auto = T("editor.lang_auto") + (langInfo.windows_lang ? ` - ${langInfo.windows_lang}` : "");
  const opts = [["auto", auto], ...langInfo.languages.map(([c, n]) => [c, `${n} (${c})`])];
  if (!opts.some(([c]) => c === cur)) opts.push([cur, cur]); // set in config.json, no such file: English is used
  sel.replaceChildren(...opts.map(([c, n]) => { const o = el("option", { value: c, text: n }); o.selected = c === cur; return o; }));
  sel.onchange = async () => {
    cfg.language = sel.value;
    applyStrings(await api.strings(sel.value));
    markDirty();
    renderAll();
    renderFav();
  };
}

// ---------- status / dirty ----------
function setStatus(text, kind = "") {
  const s = $("status");
  s.textContent = text;
  s.className = "status " + kind;
}
function markDirty() {
  if (!dirty) { dirty = true; api.set_dirty(true); }
  $("btn-save").disabled = false;
  setStatus(T("editor.unsaved"));
  validateSoon();
  previewSoon();
}
function debounce(fn, ms) {
  let t = 0;
  return (...a) => { clearTimeout(t); t = setTimeout(() => fn(...a), ms); };
}
const validateSoon = debounce(async () => {
  const err = await api.check(cfg);
  if (err) setStatus(err, "bad");
  else if (dirty) setStatus(T("editor.unsaved"));
}, 250);
const previewSoon = debounce(renderPreview, 250);

// ---------- number fields: empty = inherit ----------
function bindNum(input, obj, key, inherit) {
  input.value = obj && obj[key] !== undefined ? obj[key] : "";
  input.placeholder = inherit === undefined ? "" : String(inherit);
  input.max = String(info.ms_max);
}

// timing that a level inherits from above
function topTiming() {
  const kt = cfg.key_timing || {};
  return { hold_ms: kt.hold_ms ?? info.defaults.hold_ms, gap_ms: kt.gap_ms ?? info.defaults.gap_ms };
}
function setTiming(st) {
  const t = topTiming(), kt = st.key_timing || {};
  return { hold_ms: kt.hold_ms ?? t.hold_ms, gap_ms: kt.gap_ms ?? t.gap_ms };
}

// ---------- global ----------
function renderGlobal() {
  $("g-hotkey").value = cfg.hotkey || "";
  $("g-hotkey").oninput = () => { cfg.hotkey = $("g-hotkey").value.trim(); checkHotkey(); markDirty(); };
  $("g-idle").value = cfg.idle_close_s ?? 3;
  $("g-idle").oninput = () => { cfg.idle_close_s = Number($("g-idle").value); markDirty(); renderInherit(); };
  $("g-size").value = cfg.size_px ?? 300;
  $("g-size").oninput = () => { cfg.size_px = Number($("g-size").value); markDirty(); };
  // selected slot colors (defaults must match cfgcheck.DEFAULT_SEL_*)
  for (const [id, key, def] of [["g-sel-arc", "sel_arc_color", "#0A84FF"], ["g-sel-fill", "sel_fill_color", "#1E2C42"]]) {
    $(id).value = (cfg[key] ?? def).toLowerCase();
    $(id).oninput = () => { cfg[key] = $(id).value.toUpperCase(); markDirty(); };
  }
  const kt = () => (cfg.key_timing ||= {});
  const tidy = () => { if (cfg.key_timing && !Object.keys(cfg.key_timing).length) delete cfg.key_timing; };
  bindNum($("g-hold"), cfg.key_timing, "hold_ms", info.defaults.hold_ms);
  $("g-hold").oninput = wrapObj($("g-hold"), kt, "hold_ms", tidy);
  bindNum($("g-gap"), cfg.key_timing, "gap_ms", info.defaults.gap_ms);
  $("g-gap").oninput = wrapObj($("g-gap"), kt, "gap_ms", tidy);
  checkHotkey();
}
// oninput for timing fields: getObj creates the key_timing object on first use
function wrapObj(input, getObj, key, tidy) {
  return () => {
    const o = getObj();
    const v = input.value.trim();
    if (v === "") delete o[key]; else o[key] = Number(v);
    tidy && tidy();
    markDirty();
    renderInherit();
  };
}
async function checkHotkey() {
  const err = await api.check_hotkey($("g-hotkey").value.trim());
  $("g-hotkey-err").textContent = err;
  $("g-hotkey").classList.toggle("bad", !!err);
}

// ---------- sets ----------
function renderSets() {
  const ol = $("sets");
  ol.replaceChildren();
  cfg.sets.forEach((st, i) => {
    const li = el("li", { class: i === curSet ? "cur" : "", onclick: () => { curSet = i; curSlot = 0; renderAll(); } },
      el("span", { class: "name", text: st.name || T("editor.no_name") }),
      i === 0 ? el("span", { class: "tag", text: T("editor.first") }) : null,
      el("span", { class: "count", text: String((st.slots || []).length) }),
      el("button", { class: "icon-only", title: T("editor.move_up"), text: "▲", onclick: (e) => { e.stopPropagation(); moveSet(i, -1); } }),
      el("button", { class: "icon-only", title: T("editor.move_down"), text: "▼", onclick: (e) => { e.stopPropagation(); moveSet(i, 1); } }),
      el("button", { class: "icon-only danger", title: T("editor.del_set"), text: "✕", onclick: (e) => { e.stopPropagation(); delSet(i); } }),
    );
    ol.append(li);
  });
}
function moveSet(i, d) {
  const j = i + d;
  if (j < 0 || j >= cfg.sets.length) return;
  [cfg.sets[i], cfg.sets[j]] = [cfg.sets[j], cfg.sets[i]];
  if (curSet === i) curSet = j; else if (curSet === j) curSet = i;
  markDirty(); renderAll();
}
function delSet(i) {
  if (cfg.sets.length <= 1) { setStatus(T("editor.need_set"), "bad"); return; }
  if (!confirm(T("editor.ask_del_set", { name: cfg.sets[i].name }))) return;
  cfg.sets.splice(i, 1);
  curSet = Math.min(curSet, cfg.sets.length - 1);
  curSlot = 0;
  markDirty(); renderAll();
}
function addSet() {
  cfg.sets.push({ name: T("editor.new_set"), slots: [{ label: T("fav.E7A7"), icon: "E7A7", keys: "ctrl+z" }] });
  curSet = cfg.sets.length - 1; curSlot = 0;
  markDirty(); renderAll();
  $("s-name").select();
}

// ---------- set panel ----------
function renderSetHead() {
  const st = cfg.sets[curSet];
  $("s-name").value = st.name || "";
  $("s-name").oninput = () => { st.name = $("s-name").value; markDirty(); renderSets(); };
  // auto switch lists: comma-separated in the field, a JSON list in the file (empty -> key removed)
  const bindList = (input, key) => {
    input.value = (st[key] || []).join(", ");
    input.oninput = () => {
      const v = input.value.split(",").map((x) => x.trim()).filter((x) => x);
      if (v.length) st[key] = v; else delete st[key];
      markDirty();
    };
  };
  bindList($("s-apps"), "apps");
  bindList($("s-titles"), "titles");
  const kt = () => (st.key_timing ||= {});
  const tidy = () => { if (st.key_timing && !Object.keys(st.key_timing).length) delete st.key_timing; };
  const t = topTiming();
  bindNum($("s-hold"), st.key_timing, "hold_ms", t.hold_ms);
  $("s-hold").oninput = wrapObj($("s-hold"), kt, "hold_ms", tidy);
  bindNum($("s-gap"), st.key_timing, "gap_ms", t.gap_ms);
  $("s-gap").oninput = wrapObj($("s-gap"), kt, "gap_ms", tidy);
}
// placeholders show what an empty field inherits
function renderInherit() {
  const t = topTiming();
  $("g-hold").placeholder = String(info.defaults.hold_ms);
  $("g-gap").placeholder = String(info.defaults.gap_ms);
  $("s-hold").placeholder = String(t.hold_ms);
  $("s-gap").placeholder = String(t.gap_ms);
  const st = cfg.sets[curSet], s = setTiming(st);
  document.querySelectorAll("#slots input[data-k=hold_ms]").forEach((i) => (i.placeholder = String(s.hold_ms)));
  document.querySelectorAll("#slots input[data-k=gap_ms]").forEach((i) => (i.placeholder = String(s.gap_ms)));
  document.querySelectorAll("#slots input[data-k=close_s]").forEach((i) => (i.placeholder = String(cfg.idle_close_s ?? 3)));
}

function renderSlots() {
  const st = cfg.sets[curSet];
  const ol = $("slots");
  ol.replaceChildren();
  st.slots.forEach((s, i) => {
    // one key field: input + record button + error line; writes s[k]
    const keyField = (k, tag) => {
      const input = el("input", { class: "mono", spellcheck: "false" });
      input.value = s[k] || "";
      const err = el("small", { class: "err" });
      const check = debounce(async () => {
        const e = await api.check_keys(input.value);
        err.textContent = e;
        input.classList.toggle("bad", !!e);
      }, 200);
      input.oninput = () => { s[k] = input.value.trim(); check(); markDirty(); };
      check();
      return [el("div", { class: "keyrow" },
        tag ? el("span", { class: "dir", title: T(tag + "_tip"), text: T(tag) }) : null, input,
        el("button", { class: "rec", title: T("editor.rec_slot_tip"), text: T("editor.rec"),
          onclick: (e) => toggleRec(e.currentTarget, input, false) })), err];
    };
    const adjust = isAdjust(s);
    const kind = el("select", { class: "kind", title: T("editor.kind_tip") },
      el("option", { value: "keys", text: T("editor.kind_keys") }),
      el("option", { value: "adjust", text: T("editor.kind_adjust") }));
    kind.value = adjust ? "adjust" : "keys";
    kind.onchange = () => { setKind(s, kind.value === "adjust"); markDirty(); renderSlots(); };
    const keyCell = el("div", { class: "keycell" }, kind);
    if (adjust) {
      keyCell.append(...keyField("cw", "editor.cw"), ...keyField("ccw", "editor.ccw"));
      const cs = el("input", { type: "number", min: "0.5", max: "60", step: "0.5", "data-k": "close_s" });
      cs.value = s.close_s !== undefined ? s.close_s : "";
      cs.oninput = () => {
        const v = cs.value.trim();
        if (v === "") delete s.close_s; else s.close_s = Number(v);
        markDirty();
      };
      keyCell.append(el("label", { class: "keyrow close-s", title: T("editor.close_s_tip") },
        el("span", { text: T("editor.close_s") }), cs));
    } else {
      keyCell.append(...keyField("keys"));
    }

    const label = el("input");
    label.value = s.label || "";
    label.oninput = () => { s.label = label.value; markDirty(); };

    const num = (k) => {
      const n = el("input", { type: "number", min: "0", max: String(info.ms_max), step: "10", "data-k": k });
      n.value = s[k] !== undefined ? s[k] : "";
      n.oninput = () => {
        const v = n.value.trim();
        if (v === "") delete s[k]; else s[k] = Number(v);
        markDirty();
      };
      return n;
    };

    const li = el("li", { class: i === curSlot ? "sel" : "" },
      el("div", { class: "order" },
        el("button", { class: "icon-only", title: T("editor.move_up"), text: "▲", onclick: () => moveSlot(i, -1) }),
        el("button", { class: "icon-only", title: T("editor.move_down"), text: "▼", onclick: () => moveSlot(i, 1) })),
      el("button", { class: "glyph-btn", title: s.icon ? s.icon : T("editor.pick_icon"), text: glyph(s.icon) || "·",
        onclick: () => openIcons(s) }),
      label,
      keyCell,
      num("hold_ms"),
      num("gap_ms"),
      el("button", { class: "icon-only danger", title: T("editor.del_slot"), text: "✕", onclick: () => delSlot(i) }),
    );
    li.addEventListener("focusin", () => selectSlot(i));
    li.addEventListener("click", () => selectSlot(i));
    ol.append(li);
  });
  $("btn-add-slot").disabled = st.slots.length >= info.slots_max;
  renderInherit();
}
const isAdjust = (s) => "cw" in s || "ccw" in s;
// shortcut <-> adjust; the old keys move to the first field of the other kind
function setKind(s, adjust) {
  if (adjust === isAdjust(s)) return;
  if (adjust) {
    const k = s.keys || "";
    delete s.keys;
    s.cw = k; s.ccw = "";
  } else {
    const k = s.cw || "";
    delete s.cw; delete s.ccw; delete s.close_s;
    s.keys = k;
  }
}
function selectSlot(i) {
  if (curSlot === i) return;
  curSlot = i;
  document.querySelectorAll("#slots li").forEach((li, j) => li.classList.toggle("sel", j === i));
  previewSoon();
}
function moveSlot(i, d) {
  const sl = cfg.sets[curSet].slots, j = i + d;
  if (j < 0 || j >= sl.length) return;
  [sl[i], sl[j]] = [sl[j], sl[i]];
  curSlot = j;
  markDirty(); renderSlots();
}
function delSlot(i) {
  const sl = cfg.sets[curSet].slots;
  if (sl.length <= 1) { setStatus(T("editor.need_slot"), "bad"); return; }
  sl.splice(i, 1);
  curSlot = Math.min(curSlot, sl.length - 1);
  markDirty(); renderSlots(); renderSets();
}
function addSlot() {
  const sl = cfg.sets[curSet].slots;
  if (sl.length >= info.slots_max) return;
  sl.push({ label: T("editor.new_slot"), icon: "", keys: "" });
  curSlot = sl.length - 1;
  markDirty(); renderSlots(); renderSets();
  const inputs = $("slots").lastElementChild.querySelectorAll("input");
  inputs[0].select();
}

// ---------- key recording ----------
const MOD_CODES = { ControlLeft: "ctrl", ControlRight: "ctrl", ShiftLeft: "shift", ShiftRight: "shift",
  AltLeft: "alt", AltRight: "alt", MetaLeft: "win", MetaRight: "win" };
const NAMED = { Space: "space", Enter: "enter", NumpadEnter: "enter", Tab: "tab", Escape: "esc",
  Backspace: "backspace", Delete: "delete", Insert: "insert", Home: "home", End: "end",
  PageUp: "pgup", PageDown: "pgdn", ArrowLeft: "left", ArrowUp: "up", ArrowRight: "right", ArrowDown: "down",
  ContextMenu: "apps", Equal: "=", Minus: "-", Comma: "comma", Period: ".", Slash: "/", Semicolon: ";",
  Quote: "'", BracketLeft: "[", BracketRight: "]", Backslash: "\\", Backquote: "`",
  NumpadAdd: "numplus", NumpadSubtract: "numminus", NumpadMultiply: "numstar", NumpadDivide: "numslash",
  NumpadDecimal: "numdot" };
function keyName(code) {
  if (NAMED[code]) return NAMED[code];
  let m = /^Key([A-Z])$/.exec(code); if (m) return m[1].toLowerCase();
  m = /^Digit(\d)$/.exec(code); if (m) return m[1];
  m = /^F(\d{1,2})$/.exec(code); if (m && +m[1] <= 24) return "f" + m[1];
  m = /^Numpad(\d)$/.exec(code); if (m) return "num" + m[1];
  return null;
}
let rec = null; // {btn, input, single, chords, lone}
function toggleRec(btn, input, single) {
  if (rec) { const same = rec.btn === btn; stopRec(); if (same) return; }
  rec = { btn, input, single, chords: [], lone: null };
  btn.classList.add("on"); btn.textContent = T("editor.rec_stop");
  input.value = ""; input.placeholder = single ? T("editor.rec_press_hotkey") : T("editor.rec_press_keys");
}
function stopRec() {
  if (!rec) return;
  const r = rec; rec = null;
  r.btn.classList.remove("on"); r.btn.textContent = T("editor.rec"); r.input.placeholder = "";
  if (r.chords.length) {
    r.input.value = r.single ? r.chords[0] : r.chords.join(",");
    r.input.dispatchEvent(new Event("input"));
  } else {
    r.input.dispatchEvent(new Event("input"));
  }
}
function heldMods(e) {
  const m = [];
  if (e.ctrlKey) m.push("ctrl");
  if (e.shiftKey) m.push("shift");
  if (e.altKey) m.push("alt");
  if (e.metaKey) m.push("win");
  return m;
}
window.addEventListener("keydown", (e) => {
  if (!rec) return;
  e.preventDefault(); e.stopPropagation();
  if (e.repeat) return;
  const mod = MOD_CODES[e.code];
  if (mod) {
    rec.lone = heldMods(e).length === 1 ? mod : null; // only this modifier is down
    return;
  }
  rec.lone = null;
  const name = keyName(e.code);
  if (!name) { setStatus(T("editor.unsupported_key", { code: e.code }), "bad"); return; }
  const chord = [...heldMods(e), name].join("+");
  rec.chords.push(chord);
  rec.input.value = rec.chords.join(",");
  if (rec.single) stopRec();
}, true);
window.addEventListener("keyup", (e) => {
  if (!rec) return;
  e.preventDefault(); e.stopPropagation();
  const mod = MOD_CODES[e.code];
  if (mod && rec.lone === mod && !rec.single) { // modifier pressed and released alone, e.g. ribbon "alt"
    rec.chords.push(mod);
    rec.input.value = rec.chords.join(",");
  }
  rec.lone = null;
}, true);

// ---------- icon dialog ----------
function glyphButton(code, name) {
  return el("button", { type: "button", title: code, "data-code": code, onclick: () => pickIcon(code) },
    el("span", { class: "g", text: glyph(code) }),
    name ? el("span", { class: "n", text: name }) : el("span", { class: "c", text: code }));
}
function renderFav() {
  $("icon-fav").replaceChildren(...FAV.map((c) => glyphButton(c, T("fav." + c))));
}
function buildIcons() {  // once
  renderFav();
  $("icon-all").replaceChildren(...info.glyphs.map((c) => glyphButton(c)));
  $("icon-count").textContent = `(${info.glyphs.length})`;
  $("icon-q").oninput = () => {
    const q = $("icon-q").value.trim().toUpperCase();
    for (const b of $("icon-all").children) b.hidden = q && !b.dataset.code.includes(q);
  };
  $("icon-dlg").addEventListener("close", () => {
    if ($("icon-dlg").returnValue === "none" && iconTarget) { iconTarget.icon = ""; markDirty(); renderSlots(); }
    iconTarget = null;
  });
}
function openIcons(slot) {
  iconTarget = slot;
  document.querySelectorAll(".glyphs button").forEach((b) => b.classList.toggle("cur", b.dataset.code === slot.icon));
  $("icon-q").value = "";
  $("icon-q").dispatchEvent(new Event("input"));
  $("icon-dlg").returnValue = "";
  $("icon-dlg").showModal();
  $("icon-q").focus();
}
function pickIcon(code) {
  if (iconTarget) { iconTarget.icon = code; markDirty(); renderSlots(); }
  $("icon-dlg").close("picked");
}

// ---------- preview ----------
async function renderPreview() {
  const r = await api.preview(cfg, curSet, curSlot);
  if (r.ok) { $("pv").src = r.url; $("pv-err").textContent = ""; }
  else { $("pv").removeAttribute("src"); $("pv-err").textContent = r.error; }
}

// ---------- Knob (fw 1.3.0 settings channel) ----------
// The knob keeps these values; this window reads them when opened and writes only on 'Apply to knob'.
// Only order / hidden modes / Scroll direction / Scroll colors can change. BT always stays (pairing needs it).
const KNOB_DEFAULT = { col_v: "#3fbfb2", col_h: "#d9a23a" };
let knob = null;           // {rows: [{kind, on}], bt, names, ...} from the last read

function knobMsg(text, kind = "") {
  const m = $("knob-msg");
  m.textContent = text;
  m.className = "knob-msg " + kind;
}
function knobLock(locked) {
  $("knob-body").classList.toggle("locked", locked);
  $("knob-body").querySelectorAll("input, button, select").forEach((e) => (e.disabled = locked));
  $("knob-apply").disabled = locked;
}
function knobShow(r) {
  const rows = r.order.map((k) => ({ kind: k, on: true }));
  for (const k of r.all) if (!r.order.includes(k)) rows.push({ kind: k, on: false });
  knob = { rows, bt: r.bt, names: r.names, animationSupported: [0, 1, 2, 3, 4, 5, 6].includes(r.animation) };
  $("knob-fw").textContent = T("knob.fw", { v: r.fw });
  $("knob-rev-v").checked = r.rev_v;
  $("knob-rev-h").checked = r.rev_h;
  $("knob-col-v").value = r.col_v;
  $("knob-col-h").value = r.col_h;
  knobLock(false);
  $("knob-animation").value = knob.animationSupported ? String(r.animation) : "1";
  const fw = /^(?:1\.3\.2a(\d+)|1\.4\.(?:2|[3-9]\d*)a\d+)$/.exec(r.fw);
  $("knob-animation").querySelector('[value="3"]').disabled =
    !knob.animationSupported || (fw ? (fw[1] !== undefined && Number(fw[1]) < 15) : r.animation !== 3);
  // Radar has been supported since 1.4.2a3; values 5/6 are Zoom/Cylinder
  // only from 1.4.2a5. Earlier firmware used value 5 for removed Iris.
  const m = /^(\d+)\.(\d+)\.(\d+)(?:a(\d+))?$/.exec(r.fw || "");
  const versionAtLeast = (major, minor, patch, alpha) => {
    if (!m) return false;
    const v = [Number(m[1]), Number(m[2]), Number(m[3])];
    const target = [major, minor, patch];
    for (let i = 0; i < 3; i++) {
      if (v[i] !== target[i]) return v[i] > target[i];
    }
    return m[4] === undefined || Number(m[4]) >= alpha;
  };
  const radarAvailable = versionAtLeast(1, 4, 2, 3);
  const tunnelAvailable = versionAtLeast(1, 4, 2, 5);
  $("knob-animation").querySelector('[value="4"]').disabled =
    !knob.animationSupported || !radarAvailable;
  for (const value of ["5", "6"]) {
    $("knob-animation").querySelector('[value="' + value + '"]').disabled =
      !knob.animationSupported || !tunnelAvailable;
  }
  // Do not present the old firmware's Iris(5) as Zoom Tunnel.
  if (!tunnelAvailable && Number(r.animation) === 5) {
    $("knob-animation").value = "2";
  }
  $("knob-animation").disabled = !knob.animationSupported;
  $("knob-animation-hint").textContent = T(knob.animationSupported ? "knob.anim_hint" : "knob.anim_upgrade");
  renderKnobModes();
}
function knobError(r) {
  knob = null;
  $("knob-fw").textContent = "";
  $("knob-modes").replaceChildren();
  knobLock(true);
  knobMsg(T(r.error === "no_knob" ? "knob.no_knob" : r.error === "no_reply" ? "knob.no_reply" : "knob.failed",
    { error: r.error }), "bad");
}
function renderKnobModes() {
  const list = $("knob-modes");
  list.replaceChildren(...knob.rows.map((row, i) => {
    const isBt = row.kind === knob.bt;
    const chk = el("input", { type: "checkbox", title: isBt ? T("knob.bt_stays") : "" });
    chk.checked = row.on;
    chk.disabled = isBt;
    chk.onchange = () => { row.on = chk.checked; knobDirty(); renderKnobModes(); };
    const up = el("button", { class: "icon-only", text: "▲", title: T("editor.move_up"), onclick: () => knobMove(i, -1) });
    const dn = el("button", { class: "icon-only", text: "▼", title: T("editor.move_down"), onclick: () => knobMove(i, 1) });
    up.disabled = i === 0;
    dn.disabled = i === knob.rows.length - 1;
    return el("li", { class: row.on ? "" : "off" }, chk,
      el("span", { class: "name", text: knob.names[String(row.kind)] || `Mode ${row.kind}` }),
      isBt ? el("small", { class: "hint", text: T("knob.bt_stays") }) : null, up, dn);
  }));
}
function knobMove(i, d) {
  const j = i + d;
  if (j < 0 || j >= knob.rows.length) return;
  [knob.rows[i], knob.rows[j]] = [knob.rows[j], knob.rows[i]];
  knobDirty();
  renderKnobModes();
}
function knobDirty() {
  $("knob-status").textContent = T("knob.not_applied");
  $("knob-status").className = "status";
}
async function knobRead() {
  knobLock(true);
  knobMsg(T("knob.reading"));
  $("knob-status").textContent = "";
  const r = await api.knob_read();
  if (!r.ok) { knobError(r); return; }
  knobMsg("");
  knobShow(r);
}
async function knobApply() {
  if (!knob) return;
  const s = {
    order: knob.rows.filter((row) => row.on).map((row) => row.kind),
    rev_v: $("knob-rev-v").checked, rev_h: $("knob-rev-h").checked,
    col_v: $("knob-col-v").value, col_h: $("knob-col-h").value,
    animation: knob.animationSupported ? Number($("knob-animation").value) : null,
  };
  knobLock(true);
  const r = await api.knob_write(s);
  if (!r.ok) { knobError(r); return; }
  knobShow(r);  // the knob's answer = what it now has (on a refusal: unchanged values)
  if (r.result === 0) { $("knob-status").textContent = T("knob.applied"); $("knob-status").className = "status ok"; }
  else { $("knob-status").textContent = T("knob.rejected", { why: r.result_text }); $("knob-status").className = "status bad"; }
}
function openKnob() {
  $("knob-dlg").showModal();
  knobRead();
}

async function openBrowserScroll() {
  $("browser-scroll-dlg").showModal();
  $("browser-scroll-save").disabled = true;
  const s = $("browser-scroll-status");
  s.textContent = "";
  s.className = "status";
  try {
    const r = await api.browser_scroll_read();
    if (!r.ok) throw new Error(r.error);
    $("browser-scroll-enabled").checked = r.enabled;
    $("browser-scroll-domains").value = r.domains.join("\n");
    $("browser-scroll-save").disabled = false;
  } catch (e) {
    s.textContent = T("browser_scroll.failed");
    s.className = "status bad";
  }
}
async function saveBrowserScroll() {
  const s = $("browser-scroll-status");
  $("browser-scroll-save").disabled = true;
  try {
    const r = await api.browser_scroll_write($("browser-scroll-enabled").checked, $("browser-scroll-domains").value);
    if (!r.ok) throw new Error(r.error);
    $("browser-scroll-domains").value = r.domains.join("\n");
    s.textContent = T("browser_scroll.saved");
    s.className = "status ok";
  } catch (e) {
    s.textContent = T("browser_scroll.failed");
    s.className = "status bad";
  } finally {
    $("browser-scroll-save").disabled = false;
  }
}

// ---------- load / save ----------
function renderAll() {
  renderLang(); renderGlobal(); renderSets(); renderSetHead(); renderSlots(); previewSoon();
}
async function load() {
  const r = await api.get();
  if (r.strings) applyStrings(r);
  if (!r.ok) { setStatus(T("editor.load_failed", { error: r.error }), "bad"); return; }
  cfg = r.cfg;
  info = { glyphs: r.glyphs, defaults: r.defaults, slots_max: r.slots_max, ms_max: r.ms_max };
  curSet = Math.min(curSet, cfg.sets.length - 1);
  curSlot = 0;
  dirty = false; api.set_dirty(false);
  $("btn-save").disabled = true;
  renderAll();
  renderFav();
  if (r.error) setStatus(T("editor.file_problem", { error: r.error }), "bad");
  else setStatus(T("editor.loaded"));
  $("status").title = r.path;
}
async function save() {
  stopRec();
  const err = await api.check(cfg);
  if (err) { setStatus(err, "bad"); return; }
  const r = await api.save(cfg);
  if (!r.ok) { setStatus(r.error, "bad"); return; }
  dirty = false;
  $("btn-save").disabled = true;
  setStatus(T("editor.saved"), "ok");
}

window.addEventListener("pywebviewready", async () => {
  api = window.pywebview.api;
  $("btn-save").onclick = save;
  $("btn-reload").onclick = () => { if (!dirty || confirm(T("editor.ask_revert"))) load(); };
  $("btn-add-set").onclick = addSet;
  $("btn-knob").onclick = openKnob;
  $("btn-browser-scroll").onclick = openBrowserScroll;
  $("browser-scroll-close").onclick = () => $("browser-scroll-dlg").close();
  $("browser-scroll-save").onclick = saveBrowserScroll;
  $("knob-read").onclick = knobRead;
  $("knob-close").onclick = () => $("knob-dlg").close();
  $("knob-apply").onclick = knobApply;
  $("knob-colors").onclick = () => { $("knob-col-v").value = KNOB_DEFAULT.col_v; $("knob-col-h").value = KNOB_DEFAULT.col_h; knobDirty(); };
  for (const id of ["knob-rev-v", "knob-rev-h", "knob-col-v", "knob-col-h", "knob-animation"]) $(id).addEventListener("input", knobDirty);
  $("btn-add-slot").onclick = addSlot;
  document.querySelector("[data-rec=hotkey]").onclick = (e) => toggleRec(e.currentTarget, $("g-hotkey"), true);
  document.addEventListener("keydown", (e) => {
    if (!rec && e.ctrlKey && e.code === "KeyS") { e.preventDefault(); if (!$("btn-save").disabled) save(); }
  });
  await load();
  buildIcons();
});
