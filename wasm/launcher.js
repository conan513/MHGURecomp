const state = {
  status: null,
  ini: {},
  launcher: {},
  mods: [],
  dirty: false,
  iniDirty: {},
  launcherDirty: {},
};

const DEFAULT_INI = {
  Display: {
    Mode: 'Borderless',
    Resolution: '1920x1080',
    RenderResolution: '1920x1080',
    AspectRatio: 'Auto',
    FOV: '1.00',
    UIAnchor: 'Center',
  },
  'Anti-aliasing': { MSAA: 'Off', FXAA: 'On', FXAAMode: 'Original', SSAO: 'Off' },
  Upscaler: { FSR: 'Off', Method: 'FSR3', FSRQuality: 'NativeAA', Sharpness: '0.80' },
  Graphics: {
    AnisotropicFiltering: 'Off',
    DrawDistance: '1.0',
    SmoothGradients: 'Off',
    FixKerning: 'On',
    FixWalkCycle: 'On',
    BoldText: 'Off',
    CompatibilityMode: 'Off',
  },
  HDR: { HDR: 'Off', ToneMapper: 'RenoDRT', PeakBrightness: '1000', Bloom: '100' },
  Performance: { FPS: '60', VSync: 'On', ShowFPS: 'Off', ShaderPrewarm: 'On', JIT: 'On' },
  Controls: {
    FaceButtons: 'Position',
    ComboInputWindow: 'Lenient',
    LeftStickDeadzone: '39',
    RightStickDeadzone: '39',
    StickCameraSmoothing: 'On',
    BackgroundInput: 'On',
    KeyboardPrompts: 'On',
    MenuChord: 'On',
    TitleBackExit: 'On',
  },
  Mouse: {
    MouseSensitivity: '1.00',
    MouseSensitivityY: '1.00',
    MouseSmoothing: '0.00',
    MouseInvertY: 'Off',
    MenuMouse: 'On',
  },
  'Monster HP': { '1Player': '1.00', '2Players': '1.00', '3Players': '1.00', '4Players': '1.00' },
  'Village Quests': { VillageQuestsInHub: 'On', HubHP: '1.50' },
  'Quest Rewards': { HoldASend: 'On' },
  Multiplayer: {
    ShareUrgentCredit: 'On',
    ShareDeviantCredit: 'On',
    SyncSmallMonsters: 'On',
    LagCompensation: 'On',
  },
  'Bonus Content': { BonusContent: 'On' },
  Audio: { Volume: '100', Output: 'Stereo', MuteInBackground: 'Off' },
  Application: { Language: 'English', ButtonIcons: 'Xbox' },
};

const PRESETS = {
  vanilla: {
    'Display.Resolution': '1920x1080',
    'Display.RenderResolution': '1920x1080',
    'Performance.FPS': '30',
    'Performance.VSync': 'Smooth',
    'Anti-aliasing.MSAA': 'Off',
    'Anti-aliasing.FXAA': 'On',
    'Anti-aliasing.SSAO': 'Off',
    'Graphics.AnisotropicFiltering': 'Off',
    'Graphics.SmoothGradients': 'Off',
  },
  balanced: {
    'Display.Resolution': '1920x1080',
    'Display.RenderResolution': '1920x1080',
    'Performance.FPS': '60',
    'Performance.VSync': 'On',
    'Anti-aliasing.MSAA': 'Off',
    'Anti-aliasing.FXAA': 'On',
    'Anti-aliasing.SSAO': 'Off',
    'Graphics.AnisotropicFiltering': '4x',
    'Graphics.SmoothGradients': 'Off',
  },
  high: {
    'Display.Resolution': '1920x1080',
    'Display.RenderResolution': '1920x1080',
    'Performance.FPS': '60',
    'Performance.VSync': 'On',
    'Anti-aliasing.MSAA': '4x',
    'Anti-aliasing.FXAA': 'On',
    'Anti-aliasing.SSAO': 'On',
    'Graphics.AnisotropicFiltering': '16x',
    'Graphics.SmoothGradients': 'On',
  },
  fast: {
    'Display.Resolution': '1280x720',
    'Display.RenderResolution': '1280x720',
    'Performance.FPS': '60',
    'Performance.VSync': 'Off',
    'Anti-aliasing.MSAA': 'Off',
    'Anti-aliasing.FXAA': 'Off',
    'Anti-aliasing.SSAO': 'Off',
    'Graphics.AnisotropicFiltering': 'Off',
    'Graphics.SmoothGradients': 'Off',
  },
};

function toast(msg) {
  const el = document.getElementById('toast');
  el.textContent = msg;
  el.classList.add('show');
  clearTimeout(toast._t);
  toast._t = setTimeout(() => el.classList.remove('show'), 2600);
}

function setDirty(v) {
  state.dirty = v;
  const el = document.getElementById('dirty-indicator');
  if (v) {
    el.textContent = 'Mentetlen módosítások';
    el.classList.add('dirty');
  } else {
    el.textContent = 'Minden mentve';
    el.classList.remove('dirty');
  }
}

function fmtBytes(n) {
  if (!n) return '0 B';
  if (n < 1024) return n + ' B';
  if (n < 1048576) return (n / 1024).toFixed(1) + ' KB';
  if (n < 1073741824) return (n / 1048576).toFixed(2) + ' MB';
  return (n / 1073741824).toFixed(2) + ' GB';
}

function getIni(sec, key, fallback = '') {
  const s = state.ini[sec];
  if (s) {
    const hit = Object.keys(s).find((k) => k.toLowerCase() === key.toLowerCase());
    if (hit !== undefined) return s[hit];
  }
  const d = DEFAULT_INI[sec];
  if (d) {
    const dhit = Object.keys(d).find((k) => k.toLowerCase() === key.toLowerCase());
    if (dhit !== undefined) return d[dhit];
  }
  return fallback;
}

function isOn(val, def = false) {
  if (val === undefined || val === null || val === '') return def;
  return /^(on|true|1|yes)$/i.test(String(val).trim());
}

function splitKey(full) {
  const dot = full.indexOf('.');
  return [full.slice(0, dot), full.slice(dot + 1)];
}

function stageIni(sec, key, val) {
  if (!state.ini[sec]) state.ini[sec] = {};
  state.ini[sec][key] = String(val);
  if (!state.iniDirty[sec]) state.iniDirty[sec] = {};
  state.iniDirty[sec][key] = String(val);
  setDirty(true);
}

function stageLauncher(key, val) {
  state.launcher[key] = val;
  state.launcherDirty[key] = val;
  setDirty(true);
}

function syncOutputs(el) {
  const oid = el.dataset.out;
  if (!oid) return;
  const out = document.getElementById(oid);
  if (!out) return;
  const num = Number(el.value);
  out.textContent = Number.isFinite(num)
    ? (el.step && el.step.includes('.') ? num.toFixed(2) : String(num))
    : el.value;
}

function bindControls() {
  document.querySelectorAll('[data-ini]').forEach((el) => {
    const [sec, key] = splitKey(el.dataset.ini);
    const val = getIni(sec, key);
    if (val !== '') {
      if (el.tagName === 'SELECT') {
        const match = [...el.options].find((o) => o.value.toLowerCase() === val.toLowerCase());
        if (match) el.value = match.value;
      } else {
        el.value = val;
      }
    }
    syncOutputs(el);
    if (!el._bound) {
      el._bound = true;
      el.addEventListener('input', () => {
        syncOutputs(el);
        stageIni(sec, key, el.value);
      });
      el.addEventListener('change', () => {
        syncOutputs(el);
        stageIni(sec, key, el.value);
      });
    }
  });

  document.querySelectorAll('[data-ini-bool]').forEach((el) => {
    const [sec, key] = splitKey(el.dataset.iniBool);
    const raw = getIni(sec, key);
    if (raw !== '') el.checked = isOn(raw, el.checked);
    if (!el._bound) {
      el._bound = true;
      el.addEventListener('change', () => stageIni(sec, key, el.checked ? 'On' : 'Off'));
    }
  });

  document.querySelectorAll('[data-launcher-bool]').forEach((el) => {
    const key = el.dataset.launcherBool;
    el.checked = Boolean(state.launcher[key]);
    if (!el._bound) {
      el._bound = true;
      el.addEventListener('change', () => stageLauncher(key, el.checked));
    }
  });
}

async function saveConfig(silent = false) {
  const payload = { ini: state.iniDirty, launcher: state.launcherDirty };
  const res = await fetch('/api/config', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(payload),
  });
  if (!res.ok) throw new Error('Mentési hiba HTTP ' + res.status);
  const data = await res.json();
  state.ini = data.ini || state.ini;
  state.launcher = data.launcher || state.launcher;
  state.iniDirty = {};
  state.launcherDirty = {};
  setDirty(false);
  if (!silent) toast('Beállítások mentve!');
  await loadRawIni();
}

async function launchGame() {
  try {
    if (state.dirty) await saveConfig(true);
  } catch (e) {
    toast('Hiba mentéskor: ' + e.message);
    return;
  }
  if (state.launcher.openInNewTab) {
    window.open('/play', '_blank', 'noopener');
  } else {
    window.location.href = '/play';
  }
}

function renderStatus() {
  const st = state.status;
  if (!st) return;

  const hasWebGPU = Boolean(navigator.gpu);
  const hasSAB = typeof SharedArrayBuffer !== 'undefined' && window.crossOriginIsolated;
  let hasMem64 = false;
  try {
    // Minimal wasm64 memory probe
    hasMem64 = WebAssembly.validate(new Uint8Array([0,97,115,109,1,0,0,0,5,3,1,4,1]));
  } catch (_) {}

  const pills = [
    ['WebGPU', hasWebGPU ? 'Elérhető' : 'Hiányzik', hasWebGPU ? 'ok' : 'bad'],
    ['Memory64', hasMem64 ? 'Támogatott' : 'Flag szükséges', hasMem64 ? 'ok' : 'warn'],
    ['SharedArrayBuffer', hasSAB ? 'COI OK' : 'Hiányzik', hasSAB ? 'ok' : 'bad'],
    ['ExeFS', st.hasExeFS ? 'Megvan' : 'Hiányzik', st.hasExeFS ? 'ok' : 'bad'],
    ['RomFS', st.hasRomFS ? 'Megvan' : 'Hiányzik', st.hasRomFS ? 'ok' : 'bad'],
    ['Aktív modok', `${st.activeModCount} / ${st.modCount}`, st.activeModCount > 0 ? 'ok' : ''],
  ];

  document.getElementById('hero-checks').innerHTML = pills.map(([k, v, cls]) =>
    `<div class="stat-pill ${cls}"><span>${k}</span><strong>${v}</strong></div>`
  ).join('');

  document.getElementById('nav-mod-count').textContent = String(st.activeModCount);

  const infoRows = [
    ['Wasm build', st.hasBuild ? `${st.defaultHtml} (${st.wasmSizeMB} MB)` : 'Nincs build'],
    ['Data mappa', st.dataRoot],
    ['Mods mappa', st.modsRoot],
    ['INI fájl', st.configFile],
    ['Save mappa', st.saveRoot],
  ];
  document.getElementById('server-info').innerHTML = infoRows.map(([k, v]) =>
    `<div class="info-row"><span>${k}</span><strong title="${v}">${v}</strong></div>`
  ).join('');

  document.getElementById('mods-dir-label').textContent = st.modsRoot;

  if (st.backgrounds && st.backgrounds.length) {
    const bgLayer = document.getElementById('bg-layer');
    let idx = 0;
    const setBg = () => { bgLayer.style.backgroundImage = `url("${st.backgrounds[idx]}")`; };
    setBg();
    if (!renderStatus._bgTimer && st.backgrounds.length > 1) {
      renderStatus._bgTimer = setInterval(() => {
        idx = (idx + 1) % st.backgrounds.length;
        setBg();
      }, 12000);
    }
  }
}

function renderMods() {
  const listEl = document.getElementById('mod-list');
  document.getElementById('mod-total').textContent = String(state.mods.length);
  document.getElementById('nav-mod-count').textContent = String(state.mods.filter((m) => m.enabled).length);

  if (!state.mods.length) {
    listEl.innerHTML = '<div class="muted small">Még nincs telepített mod. Húzz ide egy <code>.zip</code> fájlt vagy tölts fel egy mod mappát!</div>';
    return;
  }

  listEl.innerHTML = '';
  state.mods.forEach((m, idx) => {
    const row = document.createElement('div');
    row.className = 'mod-item' + (m.enabled ? '' : ' disabled');

    const toggle = document.createElement('input');
    toggle.type = 'checkbox';
    toggle.checked = m.enabled;
    toggle.style.width = '18px';
    toggle.style.height = '18px';
    toggle.style.accentColor = '#e5b84b';
    toggle.addEventListener('change', async () => {
      m.enabled = toggle.checked;
      await persistModOrder();
    });

    const info = document.createElement('div');
    const nameEl = document.createElement('div');
    nameEl.className = 'mod-name';
    nameEl.textContent = m.name;
    const meta = document.createElement('div');
    meta.className = 'mod-meta';
    const badges = [];
    if (m.hasRomfs) badges.push('<span class="pill romfs">RomFS</span>');
    if (m.hasExefs) badges.push('<span class="pill exefs">ExeFS</span>');
    if (m.hasPatches) badges.push('<span class="pill patch">Patch</span>');
    if (m.conflictsWith && m.conflictsWith.length) {
      badges.push(`<span class="pill warn" title="Átfedés: ${m.conflictsWith.join(', ')}">Ütközés: ${m.conflictsWith.length}</span>`);
    }
    badges.push(`<span>${m.fileCount} fájl · ${fmtBytes(m.totalBytes)}</span>`);
    meta.innerHTML = badges.join(' ');
    info.appendChild(nameEl);
    info.appendChild(meta);

    const actions = document.createElement('div');
    actions.className = 'row-actions';
    const btnUp = document.createElement('button');
    btnUp.className = 'btn btn-secondary btn-xs';
    btnUp.textContent = '↑';
    btnUp.disabled = idx === 0;
    btnUp.addEventListener('click', async () => {
      [state.mods[idx - 1], state.mods[idx]] = [state.mods[idx], state.mods[idx - 1]];
      await persistModOrder();
    });
    const btnDn = document.createElement('button');
    btnDn.className = 'btn btn-secondary btn-xs';
    btnDn.textContent = '↓';
    btnDn.disabled = idx === state.mods.length - 1;
    btnDn.addEventListener('click', async () => {
      [state.mods[idx + 1], state.mods[idx]] = [state.mods[idx], state.mods[idx + 1]];
      await persistModOrder();
    });
    const btnDel = document.createElement('button');
    btnDel.className = 'btn btn-danger btn-xs';
    btnDel.textContent = 'Törlés';
    btnDel.addEventListener('click', async () => {
      if (!confirm(`Biztosan törlöd a "${m.name}" modot?`)) return;
      const res = await fetch('/api/mods/' + encodeURIComponent(m.name), { method: 'DELETE' });
      if (!res.ok) return toast('Törlési hiba!');
      const data = await res.json();
      state.mods = data.mods || [];
      renderMods();
      toast(`Törölve: ${m.name}`);
    });
    actions.append(btnUp, btnDn, btnDel);

    row.append(toggle, info, actions);
    listEl.appendChild(row);
  });
}

async function persistModOrder() {
  const res = await fetch('/api/mods/order', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ mods: state.mods.map((m) => ({ name: m.name, enabled: m.enabled })) }),
  });
  if (!res.ok) return toast('Mod sorrend mentési hiba!');
  const data = await res.json();
  state.mods = data.mods || state.mods;
  renderMods();
  toast('Mod sorrend mentve & overlay frissítve.');
}

async function uploadZip(file) {
  const modName = file.name.replace(/\.zip$/i, '').trim() || 'uploaded_mod';
  toast(`Feltöltés: ${file.name}…`);
  const res = await fetch('/api/mods/upload-zip?name=' + encodeURIComponent(modName), {
    method: 'POST',
    body: file,
  });
  if (!res.ok) {
    const err = await res.json().catch(() => ({}));
    return toast('ZIP hiba: ' + (err.error || res.status));
  }
  const data = await res.json();
  state.mods = data.mods || [];
  renderMods();
  toast(`Mod telepítve: ${modName}`);
}

async function uploadModFolder(fileList) {
  const files = [...fileList];
  if (!files.length) return;
  toast(`Mappa feltöltése (${files.length} fájl)…`);
  for (const file of files) {
    const relFull = (file.webkitRelativePath || file.name).replace(/\\/g, '/');
    const slash = relFull.indexOf('/');
    const modName = slash > 0 ? relFull.slice(0, slash) : 'uploaded_mod';
    const rel = slash > 0 ? relFull.slice(slash + 1) : relFull;
    const url = `/api/mods/upload-file?mod=${encodeURIComponent(modName)}&path=${encodeURIComponent(rel)}`;
    const res = await fetch(url, { method: 'POST', body: file });
    if (!res.ok) return toast(`Feltöltési hiba: ${rel}`);
  }
  await loadMods();
  toast(`Mod mappa feltöltve (${files.length} fájl)!`);
}

async function loadStatus() {
  const res = await fetch('/api/status');
  if (res.ok) { state.status = await res.json(); renderStatus(); }
}
async function loadConfig() {
  const res = await fetch('/api/config');
  if (res.ok) {
    const data = await res.json();
    state.ini = data.ini || {};
    state.launcher = data.launcher || {};
    state.iniDirty = {};
    state.launcherDirty = {};
    setDirty(false);
    bindControls();
  }
}
async function loadMods() {
  const res = await fetch('/api/mods');
  if (res.ok) {
    const data = await res.json();
    state.mods = data.mods || [];
    renderMods();
  }
}
async function loadRawIni() {
  const res = await fetch('/api/config/raw');
  if (res.ok) document.getElementById('raw-ini').value = await res.text();
}
async function loadSaves() {
  const res = await fetch('/api/saves');
  if (!res.ok) return;
  const data = await res.json();
  const el = document.getElementById('save-list');
  const files = data.files || [];
  if (!files.length) {
    el.innerHTML = `<div class="muted small">Nincs mentésfájl itt: <code>${data.saveRoot}</code></div>`;
    return;
  }
  el.innerHTML = files.map((f) =>
    `<div class="info-row"><span>${f.rel} (${fmtBytes(f.size)})</span><a class="btn btn-secondary btn-xs" href="/api/saves/download/${f.rel.split('/').map(encodeURIComponent).join('/')}">Letöltés</a></div>`
  ).join('');
}
async function loadLog() {
  const res = await fetch('/api/log?tail=32768');
  if (res.ok) {
    const pre = document.getElementById('launcher-log');
    pre.textContent = (await res.text()) || '(üres)';
    pre.scrollTop = pre.scrollHeight;
  }
}

// Navigation
document.querySelectorAll('#nav-tabs .nav-item').forEach((btn) => {
  btn.addEventListener('click', () => {
    document.querySelectorAll('#nav-tabs .nav-item').forEach((b) => b.classList.remove('active'));
    document.querySelectorAll('.tab').forEach((t) => t.classList.remove('active'));
    btn.classList.add('active');
    document.getElementById('tab-' + btn.dataset.tab).classList.add('active');
    if (btn.dataset.tab === 'tools') { loadRawIni(); loadSaves(); loadLog(); }
  });
});

// Presets
document.querySelectorAll('.preset').forEach((btn) => {
  btn.addEventListener('click', () => {
    const p = PRESETS[btn.dataset.preset];
    if (!p) return;
    Object.entries(p).forEach(([k, v]) => {
      const [sec, key] = splitKey(k);
      stageIni(sec, key, v);
    });
    bindControls();
    toast('Profil alkalmazva (ne felejts el menteni!).');
  });
});

// Buttons & uploads
document.getElementById('btn-save').addEventListener('click', () => saveConfig().catch((e) => toast(e.message)));
document.getElementById('btn-launch-main').addEventListener('click', launchGame);
document.getElementById('btn-launch-side').addEventListener('click', launchGame);

document.getElementById('btn-mod-refresh').addEventListener('click', async () => {
  const res = await fetch('/api/mods/refresh', { method: 'POST' });
  if (!res.ok) return toast('Frissítési hiba!');
  const data = await res.json();
  state.mods = data.mods || [];
  renderMods();
  toast(`Overlay frissítve (${data.romfsCount} fájl, ${data.modOverrides} mod felülírás).`);
});

document.getElementById('input-mod-zip').addEventListener('change', async (e) => {
  if (e.target.files[0]) await uploadZip(e.target.files[0]);
  e.target.value = '';
});
document.getElementById('input-mod-dir').addEventListener('change', async (e) => {
  if (e.target.files.length) await uploadModFolder(e.target.files);
  e.target.value = '';
});

const dz = document.getElementById('mod-dropzone');
dz.addEventListener('dragover', (e) => { e.preventDefault(); dz.classList.add('drag'); });
dz.addEventListener('dragleave', () => dz.classList.remove('drag'));
dz.addEventListener('drop', async (e) => {
  e.preventDefault();
  dz.classList.remove('drag');
  const files = [...(e.dataTransfer?.files || [])];
  for (const f of files) {
    if (/\.zip$/i.test(f.name)) await uploadZip(f);
  }
});

document.getElementById('btn-ini-reload').addEventListener('click', () => loadRawIni().then(() => toast('INI újratöltve.')));
document.getElementById('btn-ini-save').addEventListener('click', async () => {
  const text = document.getElementById('raw-ini').value;
  const res = await fetch('/api/config/raw', { method: 'POST', body: text });
  if (!res.ok) return toast('INI mentési hiba!');
  await loadConfig();
  toast('Nyers mhgurecomp.ini mentve!');
});

document.getElementById('input-save-upload').addEventListener('change', async (e) => {
  for (const f of [...e.target.files]) {
    await fetch('/api/saves/upload?path=' + encodeURIComponent(f.name), { method: 'POST', body: f });
  }
  e.target.value = '';
  await loadSaves();
  toast('Mentés fájl(ok) feltöltve!');
});

document.getElementById('btn-log-refresh').addEventListener('click', loadLog);
document.getElementById('btn-log-clear').addEventListener('click', async () => {
  await fetch('/api/log-clear', { method: 'POST' });
  loadLog();
  toast('Log törölve.');
});

// Boot
Promise.all([loadStatus(), loadConfig(), loadMods()]);
