// web/launcher.js — M3 master-side launcher: client ID + passcode -> manifest lookup -> {url}/t/{token}.
// Self-contained by design: own zh-Hans/zh-Hant/en dicts (locale packs come from the
// dl.tailremote.com CDN, are hash-validated against I18N_VERSION and gated by EN_DICT in
// i18n.js — adding keys there would need a version bump + CDN republish).
// Markup lives in index.html (#trlRoot, data-tr/data-tr-ph attrs untouched by applyDomI18n);
// CSS injected here (style.css untouched). Activation: overlay.js showAuth wrapper on any
// 401/authRequired, or ?launcher=1 / #launcher (?launcher=0 disables). Manifest schema
// (shared with M2/slice B): { hosts: [ { alias, url, updated } ] }.

import { getLanguage, onLanguageChange } from './i18n.js';

const LS_MANIFEST_URL = 'tailremote.launcher.manifestUrl';
const LS_MANIFEST_CACHE = 'tailremote.launcher.manifestCache';
const LS_LAST_TRY = 'tailremote.launcher.lastTry';
const LS_LAST_ALIAS = 'tailremote.launcher.lastAlias';

// Boss fills this in: GitHub raw / gist raw URL of the shared manifest.json.
// Empty = skip straight to same-origin /manifest.json, then manual mode.
const DEFAULT_MANIFEST_URL = '';

const FETCH_TIMEOUT_MS = 8000;
const PROBE_TIMEOUT_MS = 6000;
const TRY_HINT_MS = 180000;

const STR = {
  en: {
    subtitle: 'Pick a client, or enter an ID and passcode to connect directly.',
    idLabel: 'Client ID',
    idPlaceholder: 'e.g. kehu-A',
    codeLabel: 'Passcode',
    codePlaceholder: 'Passcode shown in the client app',
    urlLabel: 'Host address',
    urlPlaceholder: 'http://host:port (manual fallback)',
    connectBtn: 'Connect',
    listTitle: 'Clients',
    listRefresh: 'Refresh',
    listEmpty: 'List is empty - set a manifest URL below.',
    listLoading: 'Loading client list...',
    manifestTitle: 'Manifest settings',
    manifestPlaceholder: 'manifest.json URL (GitHub raw/gist)',
    manifestSave: 'Save',
    manifestSaved: 'Manifest URL saved.',
    skipThisHost: 'This host only - enter access code',
    errIdNotFound: 'ID not registered: {id} is not in the client list.',
    errCodeMissing: 'Enter the passcode.',
    errUrlMissing: 'Enter a host address.',
    errBadUrl: 'Invalid host address: {url}',
    errConnectFailed: 'Could not reach {url}. Check the address / that the client tool is running.',
    errBadCode: 'Passcode incorrect or changed - enter it again.',
    warnManifestFailed: 'Manifest unreachable - switched to manual address mode.',
    warnManifestCached: 'Using cached client list ({time}).',
    connecting: 'Connecting to {alias}...',
    updatedNow: 'just now',
    updatedMin: '{n} min ago',
    updatedHour: '{n} h ago',    updatedDay: '{n} d ago',
    updatedUnknown: 'unknown time',
  },
  zhHans: {
    subtitle: '选择客户，或输入 ID＋连接码直连对方机器。',
    idLabel: '客户 ID',
    idPlaceholder: '如 kehu-A',
    codeLabel: '连接码',
    codePlaceholder: '客户工具里显示的连接码',
    urlLabel: '主机地址',
    urlPlaceholder: 'http://IP:端口（手输回退）',
    connectBtn: '连接',
    listTitle: '客户清单',
    listRefresh: '刷新',
    listEmpty: '清单为空 · 可在下方「清单设置」登记 manifest 地址',
    listLoading: '清单加载…',
    manifestTitle: '清单设置',
    manifestPlaceholder: 'manifest.json 地址（GitHub raw/gist）',
    manifestSave: '保存',
    manifestSaved: '清单地址已保存。',
    skipThisHost: '只连本机 · 输入访问码',
    errIdNotFound: 'ID 未登记：{id} 不在客户清单中。',
    errCodeMissing: '请输入连接码。',
    errUrlMissing: '请输入主机地址。',
    errBadUrl: '主机地址无效：{url}',
    errConnectFailed: '无法访问 {url}，请检查地址或对方工具是否开启。',
    errBadCode: '连接码不正确或已变更，请重新输入。',
    warnManifestFailed: '清单拉取失败，已切换为手输地址模式。',
    warnManifestCached: '清单为离线缓存（{time}）。',
    connecting: '正在连接 {alias}…',
    updatedNow: '刚刚',
    updatedMin: '{n} 分钟前',
    updatedHour: '{n} 小时前',
    updatedDay: '{n} 天前',
    updatedUnknown: '时间未知',
  },
  zhHant: {
    subtitle: '選擇客戶，或輸入 ID＋連接碼直連對方機器。',
    idLabel: '客戶 ID',
    idPlaceholder: '如 kehu-A',
    codeLabel: '連接碼',
    codePlaceholder: '客戶工具裡顯示的連接碼',
    urlLabel: '主機地址',
    urlPlaceholder: 'http://IP:连接埠（手输回退）',
    connectBtn: '連接',
    listTitle: '客戶清單',
    listRefresh: '重新整理',
    listEmpty: '清單為空 · 可在下方「清單設定」登記 manifest 位址',
    listLoading: '清單載入…',
    manifestTitle: '清單設定',
    manifestPlaceholder: 'manifest.json 位址（GitHub raw/gist）',
    manifestSave: '儲存',
    manifestSaved: '清單位址已儲存。',
    skipThisHost: '只連本機 · 輸入存取碼',
    errIdNotFound: 'ID 未登記：{id} 不在客戶清單中。',
    errCodeMissing: '請輸入連接碼。',
    errUrlMissing: '請輸入主機位址。',
    errBadUrl: '主機位址無效：{url}',
    errConnectFailed: '無法存取 {url}，請檢查位址或對方工具是否開啟。',
    errBadCode: '連接碼不正確或已變更，請重新輸入。',
    warnManifestFailed: '清單載入失敗，已切換為手輸位址模式。',
    warnManifestCached: '清單為離線快取（{time}）。',
    connecting: '正在連接 {alias}…',
    updatedNow: '剛剛',
    updatedMin: '{n} 分鐘前',
    updatedHour: '{n} 小時前',
    updatedDay: '{n} 天前',
    updatedUnknown: '時間未知',
  },
};

const CSS = `
#trlRoot{position:fixed;inset:0;z-index:2147483000;display:flex;align-items:center;justify-content:center;padding:18px;overflow:auto;background:radial-gradient(1100px 700px at 50% 18%,#17181d 0%,#0c0c10 55%,#09090b 100%);color:#e8e8ec;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,'PingFang SC','Microsoft YaHei','Noto Sans SC',sans-serif;color-scheme:dark}
#trlRoot[hidden]{display:none}
.trl-card{width:min(432px,100%);background:#131318;border:1px solid #26262e;border-radius:16px;padding:22px;box-shadow:0 18px 60px rgba(0,0,0,0.55)}
.trl-brand{display:flex;align-items:center;gap:8px;font-size:14px;font-weight:650;letter-spacing:0.2px}
.trl-brand img{border-radius:5px}
.trl-sub{margin:6px 0 14px;font-size:12.5px;color:#9a9aa4;line-height:1.5}
.trl-field{margin-bottom:11px}
.trl-field label{display:block;margin-bottom:5px;font-size:11.5px;font-weight:600;color:#a9a9b4}
.trl-field input{width:100%;box-sizing:border-box;background:#0e0e13;border:1px solid #2a2a34;border-radius:10px;padding:10px 12px;font-size:14px;color:#ededf2;outline:none}
.trl-field input:focus{border-color:#5b9bf8;box-shadow:0 0 0 3px rgba(91,155,248,0.18)}
.trl-field input::placeholder{color:#5f5f6b}
.trl-primary{width:100%;margin-top:3px;background:#3d7ef2;border:none;border-radius:10px;padding:11px 12px;font-size:14px;font-weight:650;color:#fff;cursor:pointer}
.trl-primary:hover{background:#518cf5}
.trl-primary:disabled{opacity:0.55;cursor:default}
.trl-error{margin:10px 0 0;font-size:12.5px;color:#f87171;line-height:1.45}
.trl-status{margin:10px 0 0;font-size:12px;color:#9a9aa4;line-height:1.45}
.trl-listbox{margin-top:16px;border-top:1px solid #22222a;padding-top:12px}
.trl-listhead{display:flex;align-items:center;justify-content:space-between;margin-bottom:7px}
.trl-listhead span{font-size:11.5px;font-weight:650;color:#a9a9b4}
.trl-ghost{background:transparent;border:1px solid #2a2a34;border-radius:8px;padding:4px 10px;font-size:11.5px;color:#b7b7c2;cursor:pointer}
.trl-ghost:hover{border-color:#3a3a46;color:#e8e8ec}
.trl-list{list-style:none;margin:0;padding:0;max-height:216px;overflow:auto}
.trl-row{display:flex;align-items:center;gap:10px;padding:8px 10px;border:1px solid transparent;border-radius:10px;cursor:pointer}
.trl-row:hover{background:#191920}
.trl-row-sel{border-color:#3d7ef2;background:#141a26}
.trl-rowmain{display:flex;flex-direction:column;gap:2px;min-width:0;flex:1}
.trl-rowmain strong{font-size:13px;color:#ededf2}
.trl-rowurl{font-size:11px;color:#83838f;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.trl-rowtime{font-size:10.5px;color:#6d6d79;white-space:nowrap}
.trl-empty{margin:4px 0 0;font-size:11.5px;color:#777783;line-height:1.5}
.trl-settings{margin-top:12px}
.trl-settings summary{font-size:11.5px;color:#8b8b96;cursor:pointer;user-select:none}
.trl-settingsrow{display:flex;gap:8px;margin-top:8px}
.trl-settingsrow input{flex:1;min-width:0;box-sizing:border-box;background:#0e0e13;border:1px solid #2a2a34;border-radius:8px;padding:7px 10px;font-size:12px;color:#ededf2;outline:none}
.trl-skip{width:100%;margin-top:14px}
`;

const state = {
  visible: false,
  busy: false,
  busyConnect: false,
  manifestTried: false,
  hosts: [],
  selected: -1,
  origin: '',
  err: null,
  warn: null,
  onSkip: null,
  lastMessage: '',
};
let autoDone = false;

const root = document.getElementById('trlRoot');
const errEl = document.getElementById('trlError');
const statusEl = document.getElementById('trlStatus');
const idField = document.getElementById('trlId');
const codeField = document.getElementById('trlCode');
const urlField = document.getElementById('trlUrl');
const connectBtn = document.getElementById('trlConnect');
const listEl = document.getElementById('trlList');
const emptyEl = document.getElementById('trlListEmpty');
const refreshBtn = document.getElementById('trlRefresh');
const skipBtn = document.getElementById('trlSkip');
const manifestUrlInput = document.getElementById('trlManifestUrl');
const saveManifestBtn = document.getElementById('trlManifestSave');

function ready() {
  return Boolean(root && idField && codeField && urlField && connectBtn);
}

function lsGet(key) {
  try { return String(localStorage.getItem(key) || ''); } catch (e) { return ''; }
}

function lsSet(key, val) {
  try { localStorage.setItem(key, String(val)); } catch (e) { /* private mode */ }
}

function lsJson(key) {
  try {
    const v = localStorage.getItem(key);
    return v ? JSON.parse(v) : null;
  } catch (e) { return null; }
}

function safeOrigin() {
  try {
    const o = new URL(location.href).origin;
    return o && o !== 'null' ? o : location.href.split('#')[0].replace(/\/$/, '');
  } catch (e) { return ''; }
}

function schemeOf(u) {
  try { return new URL(u, location.href).protocol; } catch (e) { return ''; }
}

function disabled() {
  try { return new URLSearchParams(location.search).get('launcher') === '0'; } catch (e) { return false; }
}

function paramMode() {
  if (disabled()) return false;
  try { if (new URLSearchParams(location.search).has('launcher')) return true; } catch (e) { /* noop */ }
  const h = String(location.hash || '').replace(/^#/, '').split('&')[0];
  return h === 'launcher';
}

function dictFor(lang) {
  const l = String(lang || '');
  if (/^zh/i.test(l)) return /hant|tw|hk|mo/i.test(l) ? STR.zhHant : STR.zhHans;
  return STR.en;
}

function lt(key, vars) {
  const d = dictFor(getLanguage());
  let s = Object.prototype.hasOwnProperty.call(d, key) ? d[key] : null;
  if (s == null) s = STR.en[key] || key;
  if (vars) {
    for (const k of Object.keys(vars)) s = s.split('{' + k + '}').join(String(vars[k]));
  }
  return s;
}

function relTime(iso) {
  const ms = Date.parse(String(iso || ''));
  if (!Number.isFinite(ms)) return lt('updatedUnknown');
  const diff = Date.now() - ms;
  if (diff < 60000) return lt('updatedNow');
  const min = Math.floor(diff / 60000);
  if (min < 60) return lt('updatedMin', { n: min });
  const hr = Math.floor(min / 60);
  if (hr < 24) return lt('updatedHour', { n: hr });
  return lt('updatedDay', { n: Math.floor(hr / 24) });
}

function normalizeUrl(u) {
  let s = String(u || '').trim().replace(/\s+/g, '');
  if (!s) return '';
  if (!/^https?:\/\//i.test(s)) {
    if (/^\/\//.test(s)) s = 'http:' + s;
    else s = 'http://' + s.replace(/^\/+/, '');
  }
  return s;
}

// Manifest entries carry the host's LAN/VPN address. When the launcher is opened
// from a public vantage (router.fanoyi.com via DNAT, or a phone on cellular) the
// LAN URL is unreachable, so rewrite a private entry URL to the launcher's own
// origin (host + port), keeping path/token intact.
function isPrivateHost(host) {
  const h = String(host || '').toLowerCase().replace(/^\[|\]$/g, '');
  if (h === 'localhost' || h.endsWith('.local')) return true;
  return /^(127\.|10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.|100\.(6[4-9]|[7-9]\d|1[01]\d|12[0-7])\.)/.test(h)
    || /^f[cd][0-9a-f]{2}:/.test(h);
}

function retargetToOrigin(url) {
  try {
    const u = new URL(url);
    const o = new URL(window.location.origin);
    if (!isPrivateHost(u.hostname) || isPrivateHost(o.hostname)) return url;
    if (u.hostname === o.hostname) return url;
    u.hostname = o.hostname;
    u.port = o.port;
    return u.toString();
  } catch { return url; }
}

function normalizeHosts(data) {
  const raw = Array.isArray(data && data.hosts) ? data.hosts : [];
  const out = [];
  const seen = new Set();
  for (const item of raw) {
    const alias = String((item && item.alias) || '').trim();
    const url = retargetToOrigin(normalizeUrl((item && item.url) || ''));
    if (!alias || !url) continue;
    const key = alias.toLowerCase();
    if (seen.has(key)) continue;
    seen.add(key);
    out.push({ alias, url, updated: String((item && item.updated) || '') });
  }
  out.sort((a, b) => a.alias.localeCompare(b.alias, 'zh-Hans-CN', { sensitivity: 'base' }));
  return out;
}

function buildTarget(baseUrl, code) {
  let b = normalizeUrl(baseUrl);
  if (!b) return '';
  b = b.replace(/\/t\/[^/?#]*$/, '');
  b = b.replace(/\/+$/, '');
  const c = encodeURIComponent(String(code || '').trim());
  if (!c) return '';
  if (b.includes('?')) return b + (/[?&]$/.test(b) ? '' : '&') + 'token=' + c;
  return b + '/t/' + c;
}

async function fetchJson(url, timeoutMs) {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), timeoutMs);
  try {
    const res = await fetch(url, { cache: 'no-store', signal: ctrl.signal });
    if (!res.ok) throw new Error('HTTP ' + res.status);
    return await res.json();
  } finally {
    clearTimeout(timer);
  }
}

function probeReachable(base) {
  return new Promise((resolve) => {
    let ctrl;
    try { ctrl = new AbortController(); } catch (e) { resolve(true); return; }
    const timer = setTimeout(() => ctrl.abort(), PROBE_TIMEOUT_MS);
    const url = normalizeUrl(base).replace(/\/+$/, '') + '/viewer.webmanifest';
    fetch(url, { mode: 'no-cors', cache: 'no-store', signal: ctrl.signal })
      .then(() => { clearTimeout(timer); resolve(true); })
      .catch(() => { clearTimeout(timer); resolve(false); });
  });
}

function showErr(key, vars) {
  state.err = { key, vars: vars || null };
  if (errEl) {
    errEl.textContent = lt(key, vars);
    errEl.hidden = false;
  }
}

function clearErr() {
  state.err = null;
  if (errEl) errEl.hidden = true;
}

function showStatus(key, vars) {
  state.warn = { key, vars: vars || null };
  if (statusEl) {
    statusEl.textContent = lt(key, vars);
    statusEl.hidden = false;
  }
}

function showStatusText(text) {
  state.warn = { text: String(text) };
  if (statusEl) {
    statusEl.textContent = String(text);
    statusEl.hidden = false;
  }
}

function hideStatus() {
  state.warn = null;
  if (statusEl) statusEl.hidden = true;
}

function renderList() {
  if (!listEl) return;
  listEl.textContent = '';
  if (emptyEl) emptyEl.hidden = !(state.manifestTried && !state.busy && !state.hosts.length);
  state.hosts.forEach((h, i) => {
    const li = document.createElement('li');
    li.className = 'trl-row' + (i === state.selected ? ' trl-row-sel' : '');
    li.setAttribute('role', 'button');
    li.tabIndex = 0;
    const main = document.createElement('div');
    main.className = 'trl-rowmain';
    const nm = document.createElement('strong');
    nm.textContent = h.alias;
    const ur = document.createElement('span');
    ur.className = 'trl-rowurl';
    ur.textContent = h.url;
    main.appendChild(nm);
    main.appendChild(ur);
    const tm = document.createElement('span');
    tm.className = 'trl-rowtime';
    tm.textContent = relTime(h.updated);
    li.appendChild(main);
    li.appendChild(tm);
    const choose = () => selectHost(i, true);
    li.addEventListener('click', choose);
    li.addEventListener('keydown', (e) => {
      if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); choose(); }
    });
    listEl.appendChild(li);
  });
}

function render() {
  if (!root) return;
  for (const el of document.querySelectorAll('[data-tr]')) {
    el.textContent = lt(el.getAttribute('data-tr'));
  }
  for (const el of document.querySelectorAll('[data-tr-ph]')) {
    el.placeholder = lt(el.getAttribute('data-tr-ph'));
  }
  renderList();
  if (state.err && errEl) {
    errEl.textContent = state.err.text || lt(state.err.key, state.err.vars);
    errEl.hidden = false;
  }
  if (state.warn && statusEl) {
    statusEl.textContent = state.warn.text || lt(state.warn.key, state.warn.vars);
    statusEl.hidden = false;
  }
}

function selectHost(i, focusCode) {
  if (i < 0 || i >= state.hosts.length) return;
  state.selected = i;
  idField.value = state.hosts[i].alias;
  urlField.value = state.hosts[i].url;
  lsSet(LS_LAST_ALIAS, state.hosts[i].alias);
  if (focusCode) clearErr();
  renderList();
  if (focusCode) setTimeout(() => codeField.focus(), 0);
}

function preselectCurrent() {
  if (state.selected >= 0 && state.selected < state.hosts.length) return;
  let alias = '';
  try {
    const h = window.__trViewerGetHost ? window.__trViewerGetHost() : null;
    alias = String((h && h.direct && h.direct.alias) || (h && h.name) || '');
  } catch (e) { alias = ''; }
  if (!alias) alias = lsGet(LS_LAST_ALIAS).trim();
  if (!alias) return;
  const idx = state.hosts.findIndex((h) => h.alias.toLowerCase() === alias.toLowerCase());
  if (idx >= 0) selectHost(idx, false);
  else idField.value = alias;
}

function applyLastTryHint() {
  const last = lsJson(LS_LAST_TRY);
  if (!last || !last.ts || !last.url) return;
  if (Date.now() - Number(last.ts) > TRY_HINT_MS) return;
  let same = false;
  try { same = new URL(last.url, location.href).origin === safeOrigin(); } catch (e) { same = false; }
  if (!same) return;
  showErr('errBadCode');
  if (last.code) codeField.value = String(last.code);
  if (last.alias) {
    idField.value = String(last.alias);
    const idx = state.hosts.findIndex((h) => h.alias.toLowerCase() === String(last.alias).toLowerCase());
    if (idx >= 0) selectHost(idx, false);
  }
}

function manifestSources() {
  const out = [];
  let q = '';
  try { q = String(new URLSearchParams(location.search).get('manifest') || '').trim(); } catch (e) { q = ''; }
  if (q) out.push({ url: q, persist: true });
  const stored = lsGet(LS_MANIFEST_URL).trim();
  if (stored) out.push({ url: stored, persist: false });
  const def = DEFAULT_MANIFEST_URL.trim();
  if (def) out.push({ url: def, persist: false });
  const origin = safeOrigin();
  if (origin) out.push({ url: origin + '/manifest.json', persist: false });
  return out;
}

async function loadManifest() {
  if (state.busy) return;
  state.busy = true;
  state.manifestTried = true;
  clearErr();
  showStatus('listLoading');
  let result = null;
  for (const src of manifestSources()) {
    try {
      const data = await fetchJson(src.url, FETCH_TIMEOUT_MS);
      const hosts = normalizeHosts(data);
      if (src.persist) lsSet(LS_MANIFEST_URL, src.url);
      lsSet(LS_MANIFEST_CACHE, JSON.stringify({ url: src.url, ts: Date.now(), hosts }));
      result = { hosts, cached: false, ts: Date.now() };
      break;
    } catch (e) { /* try next source */ }
  }
  if (!result) {
    const cache = lsJson(LS_MANIFEST_CACHE);
    if (cache && Array.isArray(cache.hosts)) {
      const hosts = normalizeHosts({ hosts: cache.hosts });
      if (hosts.length) result = { hosts, cached: true, ts: Number(cache.ts) || 0 };
    }
  }
  state.busy = false;
  if (result) {
    state.hosts = result.hosts;
    if (result.cached) showStatus('warnManifestCached', { time: relTime(result.ts) });
    else hideStatus();
  } else {
    state.hosts = [];
    showStatus('warnManifestFailed');
  }
  renderList();
  preselectCurrent();
}

async function onConnect() {
  if (!ready() || state.busyConnect || !state.visible) return;
  clearErr();
  const id = idField.value.trim();
  const code = codeField.value.trim();
  let base = urlField.value.trim();
  let alias = id;
  if (id && state.hosts.length) {
    const idx = state.hosts.findIndex((h) => h.alias.toLowerCase() === id.toLowerCase());
    if (idx < 0) {
      showErr('errIdNotFound', { id });
      idField.focus();
      return;
    }
    state.selected = idx;
    alias = state.hosts[idx].alias;
    base = state.hosts[idx].url;
    urlField.value = base;
    renderList();
  }
  if (!code) {
    showErr('errCodeMissing');
    codeField.focus();
    return;
  }
  if (!base) base = state.origin;
  if (!base) {
    showErr('errUrlMissing');
    urlField.focus();
    return;
  }
  const target = buildTarget(base, code);
  if (!target) {
    showErr('errBadUrl', { url: base });
    return;
  }
  lsSet(LS_LAST_TRY, JSON.stringify({ url: base, code, alias, ts: Date.now() }));
  if (alias) lsSet(LS_LAST_ALIAS, alias);
  state.busyConnect = true;
  connectBtn.disabled = true;
  showStatus('connecting', { alias: alias || base });
  const ok = await probeReachable(base);
  state.busyConnect = false;
  connectBtn.disabled = false;
  if (!ok && schemeOf(target) === location.protocol) {
    hideStatus();
    showErr('errConnectFailed', { url: base });
    return;
  }
  location.assign(target);
}

function onSaveManifest() {
  const v = manifestUrlInput.value.trim();
  if (!v) return;
  lsSet(LS_MANIFEST_URL, v);
  showStatusText(lt('manifestSaved'));
  loadManifest();
}

function enterToConnect(e) {
  if (e.key === 'Enter') {
    e.preventDefault();
    onConnect();
  }
}

function focusPrimary() {
  if (!state.visible) return;
  const el = state.hosts.length ? idField : codeField;
  if (el) el.focus();
}

function show(o) {
  state.visible = true;
  state.origin = o.origin || state.origin || safeOrigin();
  if (o.onSkip) state.onSkip = o.onSkip;
  state.lastMessage = o.message || '';
  root.hidden = false;
  if (!urlField.value.trim()) urlField.value = state.origin;
  if (manifestUrlInput && !manifestUrlInput.value.trim()) manifestUrlInput.value = lsGet(LS_MANIFEST_URL).trim();
  applyLastTryHint();
  render();
  if (!state.hosts.length && !state.manifestTried) loadManifest();
  else renderList();
  setTimeout(focusPrimary, 0);
}

function skip() {
  if (!state.visible) return;
  state.visible = false;
  root.hidden = true;
  autoDone = true;
  const cb = state.onSkip;
  const msg = state.lastMessage || '';
  if (cb) cb(msg);
}

export function maybeShowLauncher(opts) {
  const o = opts || {};
  if (!ready()) return false;
  if (disabled()) return false;
  const param = paramMode();
  if (!o.force && !o.auto && !param) return false;
  if (state.visible) {
    if (o.onSkip) state.onSkip = o.onSkip;
    if (o.message) showStatusText(String(o.message));
    return true;
  }
  if (o.auto && autoDone && !param) return false;
  show({
    origin: o.origin || safeOrigin(),
    onSkip: o.onSkip || null,
    message: o.message || '',
  });
  return true;
}

function selfStart() {
  if (!root) return;
  if (paramMode()) maybeShowLauncher({ origin: safeOrigin(), force: true });
}

function injectCss() {
  if (document.getElementById('trlStyle')) return;
  const tag = document.createElement('style');
  tag.id = 'trlStyle';
  tag.textContent = CSS;
  document.head.appendChild(tag);
}

if (root) {
  injectCss();
  connectBtn.addEventListener('click', onConnect);
  if (refreshBtn) refreshBtn.addEventListener('click', () => loadManifest());
  if (skipBtn) skipBtn.addEventListener('click', skip);
  if (saveManifestBtn) saveManifestBtn.addEventListener('click', onSaveManifest);
  idField.addEventListener('keydown', enterToConnect);
  codeField.addEventListener('keydown', enterToConnect);
  urlField.addEventListener('keydown', enterToConnect);
  document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && state.visible) skip(); });
  onLanguageChange(() => render());
  render();
  setTimeout(selfStart, 0);
}
