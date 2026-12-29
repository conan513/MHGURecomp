// Zero-dependency Node.js Web Launcher & COI HTTP Server for MHGURecomp Wasm64 / WebGPU.
//
// Features:
//   - COOP/COEP headers required by SharedArrayBuffer (Emscripten -pthread)
//   - Full Web Launcher UI at / (settings, recomp & custom patches, mod manager, saves, logs)
//   - Game runner at /play (serves build-wasm/mhgurecomp-full.html or mhgurecomp.html)
//   - Virtual RomFS mod overlay: /data/romfs/* and /api/romfs-manifest(.txt) merge enabled mods
//     in load_order.txt order (later mod overrides earlier mod) with HTTP Range 206 streaming!
//   - ExeFS mod/patch API (/api/mods/exefs) for .pchtxt / .ips / subsdk* preloading into MEMFS
//   - Mod management API (/api/mods, /api/mods/order, /api/mods/upload, DELETE /api/mods/:name)
//   - Persistent mhgurecomp.ini + launcher settings API (/api/config, /api/config/raw)
//   - Save backup/restore API (/api/saves, /api/saves/download/*, /api/saves/upload)
//   - Live browser log API (/api/log, /api/log-clear, /api/log/download)
//
// Usage:
//   node wasm/coi-server.mjs [port] [buildDir] [dataDir] [modsDir]
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { execFile } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '..');
const port = Number(process.argv[2] || process.env.PORT || 8080);
const buildRoot = path.resolve(process.argv[3] || process.env.MHGU_BUILD_DIR || path.join(repoRoot, 'build-wasm'));
const dataRoot = path.resolve(process.argv[4] || process.env.MHGU_DATA_DIR || 'E:\\MHGU\\data');
const modsRoot = path.resolve(process.argv[5] || process.env.MHGU_MODS_DIR || path.join(repoRoot, 'mods'));
const configFile = path.resolve(process.env.MHGU_CONFIG_FILE || path.join(buildRoot, 'mhgurecomp.ini'));
const launcherCfgFile = path.resolve(process.env.MHGU_LAUNCHER_CONFIG || path.join(buildRoot, 'wasm-launcher.json'));
const saveRoot = path.resolve(process.env.MHGU_SAVE_DIR || path.join(buildRoot, 'save'));
const logFile = path.join(buildRoot, 'browser.log');
const bgRoot = path.join(repoRoot, 'backgrounds');
const MODS_LIST_MARK = '# mhgurecomp load order';

const DEFAULT_LAUNCHER_CFG = {
  autoFullscreenOnPlay: false,
  keepFullscreenOnMovie: true,
  skipIntroMovies: false,
  showLogByDefault: false,
  startMuted: false,
  openInNewTab: false,
};

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.txt': 'text/plain; charset=utf-8',
  '.ini': 'text/plain; charset=utf-8',
  '.log': 'text/plain; charset=utf-8',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.jpeg': 'image/jpeg',
  '.webp': 'image/webp',
  '.svg': 'image/svg+xml',
  '.ico': 'image/x-icon',
  '.mp4': 'video/mp4',
};

function setCoiHeaders(res) {
  res.setHeader('Cross-Origin-Opener-Policy', 'same-origin');
  res.setHeader('Cross-Origin-Embedder-Policy', 'require-corp');
  res.setHeader('Cross-Origin-Resource-Policy', 'same-origin');
  res.setHeader('Cache-Control', 'no-store, no-cache, must-revalidate');
  res.setHeader('Pragma', 'no-cache');
}

function sendJson(res, status, obj) {
  const body = JSON.stringify(obj, null, 2);
  setCoiHeaders(res);
  res.writeHead(status, {
    'Content-Type': 'application/json; charset=utf-8',
    'Content-Length': Buffer.byteLength(body),
  });
  res.end(body);
}

function sendText(res, status, text, contentType = 'text/plain; charset=utf-8') {
  setCoiHeaders(res);
  res.writeHead(status, {
    'Content-Type': contentType,
    'Content-Length': Buffer.byteLength(text),
  });
  res.end(text);
}

function readBodyBuffer(req, maxBytes = 256 * 1024 * 1024) {
  return new Promise((resolve, reject) => {
    const chunks = [];
    let total = 0;
    req.on('data', (chunk) => {
      total += chunk.length;
      if (total > maxBytes) {
        reject(new Error('Body too large'));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on('end', () => resolve(Buffer.concat(chunks)));
    req.on('error', reject);
  });
}

async function readJsonBody(req, maxBytes = 4 * 1024 * 1024) {
  const buf = await readBodyBuffer(req, maxBytes);
  if (!buf.length) return {};
  return JSON.parse(buf.toString('utf8'));
}

function isInside(parent, child) {
  const p = path.resolve(parent);
  const c = path.resolve(child);
  return c === p || c.startsWith(p + path.sep);
}

function sanitizeModName(name) {
  const clean = String(name || '').trim().replace(/[<>:"/\\|?*\x00-\x1f]/g, '_');
  if (!clean || clean === '.' || clean === '..') return null;
  return clean.slice(0, 120);
}

function sanitizeRelPath(rel) {
  const parts = String(rel || '').replace(/\\/g, '/').split('/').filter((p) => p && p !== '.');
  if (!parts.length || parts.some((p) => p === '..' || p.includes('\0'))) return null;
  return parts.join('/');
}

function resolveCaseInsensitive(rootDir, relPath) {
  if (!rootDir || !fs.existsSync(rootDir)) return null;
  const parts = String(relPath || '').replace(/\\/g, '/').split('/').filter((p) => p && p !== '.');
  let cur = rootDir;
  for (const part of parts) {
    if (part === '..') return null;
    const direct = path.join(cur, part);
    if (fs.existsSync(direct)) {
      cur = direct;
      continue;
    }
    let entries;
    try { entries = fs.readdirSync(cur); } catch { return null; }
    const lower = part.toLowerCase();
    const match = entries.find((e) => e.toLowerCase() === lower);
    if (!match) return null;
    cur = path.join(cur, match);
  }
  if (!isInside(rootDir, cur)) return null;
  return path.resolve(cur);
}

function serveFileWithRange(req, res, fullPath, downloadName = null) {
  fs.stat(fullPath, (err, st) => {
    if (err || !st.isFile()) {
      setCoiHeaders(res);
      res.writeHead(404);
      res.end('Not found');
      return;
    }
    const ext = path.extname(fullPath).toLowerCase();
    const contentType = MIME[ext] || 'application/octet-stream';
    const total = st.size;
    setCoiHeaders(res);
    res.setHeader('Accept-Ranges', 'bytes');
    if (downloadName) {
      res.setHeader('Content-Disposition', `attachment; filename="${downloadName.replace(/"/g, '_')}"`);
    }

    const range = req.headers.range;
    if (range) {
      const m = /^bytes=(\d*)-(\d*)$/.exec(range);
      if (!m) {
        res.writeHead(416, { 'Content-Range': `bytes */${total}` });
        res.end();
        return;
      }
      const start = m[1] ? Number(m[1]) : 0;
      const end = m[2] ? Math.min(Number(m[2]), total - 1) : total - 1;
      if (Number.isNaN(start) || Number.isNaN(end) || start > end || start >= total) {
        res.writeHead(416, { 'Content-Range': `bytes */${total}` });
        res.end();
        return;
      }
      res.writeHead(206, {
        'Content-Type': contentType,
        'Content-Range': `bytes ${start}-${end}/${total}`,
        'Content-Length': end - start + 1,
      });
      if (req.method === 'HEAD') { res.end(); return; }
      fs.createReadStream(fullPath, { start, end }).pipe(res);
      return;
    }

    res.writeHead(200, {
      'Content-Type': contentType,
      'Content-Length': total,
    });
    if (req.method === 'HEAD') { res.end(); return; }
    fs.createReadStream(fullPath).pipe(res);
  });
}

function defaultHtml() {
  const full = path.join(buildRoot, 'mhgurecomp-full.html');
  if (fs.existsSync(full)) return 'mhgurecomp-full.html';
  const base = path.join(buildRoot, 'mhgurecomp.html');
  return fs.existsSync(base) ? 'mhgurecomp.html' : null;
}

// ---------------------------------------------------------------------------
// INI parser / updater (preserves comments, blank lines, and unknown keys)
// ---------------------------------------------------------------------------
function readIniRaw() {
  try {
    if (fs.existsSync(configFile)) return fs.readFileSync(configFile, 'utf8');
  } catch (_) {}
  return '';
}

function parseIni(text) {
  const out = {};
  let section = '';
  for (const rawLine of String(text || '').split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line || line.startsWith(';') || line.startsWith('#')) continue;
    const sec = /^\[([^\]]+)\]$/.exec(line);
    if (sec) {
      section = sec[1].trim();
      if (!out[section]) out[section] = {};
      continue;
    }
    const eq = line.indexOf('=');
    if (eq > 0 && section) {
      const k = line.slice(0, eq).trim();
      const v = line.slice(eq + 1).trim();
      out[section][k] = v;
    }
  }
  return out;
}

function applyIniUpdates(existingText, updates) {
  const lines = existingText ? existingText.replace(/\r\n/g, '\n').split('\n') : [];
  const pending = new Map();
  for (const [sec, kv] of Object.entries(updates || {})) {
    if (!kv || typeof kv !== 'object') continue;
    const m = new Map();
    for (const [k, v] of Object.entries(kv)) {
      if (v === undefined || v === null) continue;
      m.set(k.toLowerCase(), { key: k, val: String(v) });
    }
    if (m.size) pending.set(sec.toLowerCase(), { name: sec, keys: m });
  }

  let curSec = '';
  let curSecObj = null;
  const flushCurSection = (targetArr) => {
    if (!curSecObj || !curSecObj.keys.size) return;
    for (const { key, val } of curSecObj.keys.values()) {
      targetArr.push(`${key} = ${val}`);
    }
    curSecObj.keys.clear();
    pending.delete(curSec);
  };

  const out = [];
  for (const line of lines) {
    const trimmed = line.trim();
    const sec = /^\[([^\]]+)\]$/.exec(trimmed);
    if (sec) {
      if (curSecObj) {
        // Insert remaining keys for previous section before the blank line separating sections
        let trailingBlanks = 0;
        while (out.length && out[out.length - 1].trim() === '') {
          out.pop();
          trailingBlanks++;
        }
        flushCurSection(out);
        for (let i = 0; i < trailingBlanks; i++) out.push('');
      }
      curSec = sec[1].trim().toLowerCase();
      curSecObj = pending.get(curSec) || null;
      out.push(line);
      continue;
    }
    if (curSecObj && !trimmed.startsWith(';') && !trimmed.startsWith('#')) {
      const eq = trimmed.indexOf('=');
      if (eq > 0) {
        const kLower = trimmed.slice(0, eq).trim().toLowerCase();
        if (curSecObj.keys.has(kLower)) {
          const entry = curSecObj.keys.get(kLower);
          out.push(`${entry.key} = ${entry.val}`);
          curSecObj.keys.delete(kLower);
          continue;
        }
      }
    }
    out.push(line);
  }
  if (curSecObj) flushCurSection(out);
  for (const secObj of pending.values()) {
    if (!secObj.keys.size) continue;
    if (out.length && out[out.length - 1].trim() !== '') out.push('');
    out.push(`[${secObj.name}]`);
    for (const { key, val } of secObj.keys.values()) {
      out.push(`${key} = ${val}`);
    }
  }
  return out.join('\n').replace(/\n*$/, '\n');
}

function readLauncherCfg() {
  try {
    if (fs.existsSync(launcherCfgFile)) {
      return { ...DEFAULT_LAUNCHER_CFG, ...JSON.parse(fs.readFileSync(launcherCfgFile, 'utf8')) };
    }
  } catch (_) {}
  return { ...DEFAULT_LAUNCHER_CFG };
}

function writeLauncherCfg(patch) {
  const next = { ...readLauncherCfg(), ...(patch || {}) };
  fs.mkdirSync(path.dirname(launcherCfgFile), { recursive: true });
  fs.writeFileSync(launcherCfgFile, JSON.stringify(next, null, 2), 'utf8');
  return next;
}

// ---------------------------------------------------------------------------
// Mods inventory, load_order.txt (compatible with runtime/modorder.c), overlay
// ---------------------------------------------------------------------------
function findDirCI(baseDir, wantName, maxDepth = 3) {
  const want = wantName.toLowerCase();
  const queue = [{ dir: baseDir, depth: 0 }];
  while (queue.length) {
    const { dir, depth } = queue.shift();
    let entries;
    try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { continue; }
    for (const e of entries) {
      if (!e.isDirectory() || e.name.startsWith('.')) continue;
      const full = path.join(dir, e.name);
      if (e.name.toLowerCase() === want) return full;
      if (depth < maxDepth) queue.push({ dir: full, depth: depth + 1 });
    }
  }
  return null;
}

function findModRomfs(modDir) {
  const r = findDirCI(modDir, 'romfs', 3);
  if (r) return r;
  const n = findDirCI(modDir, 'nativeNX', 3);
  return n ? path.dirname(n) : null;
}

function findModExefs(modDir) {
  return findDirCI(modDir, 'exefs', 3);
}

function walkFiles(dir, rel = '', acc = []) {
  let entries;
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return acc; }
  for (const e of entries) {
    if (e.name.startsWith('.')) continue;
    const full = path.join(dir, e.name);
    const r = rel ? `${rel}/${e.name}` : e.name;
    if (e.isDirectory()) walkFiles(full, r, acc);
    else if (e.isFile()) {
      try {
        const st = fs.statSync(full);
        acc.push({ rel: r, full, size: st.size });
      } catch (_) {}
    }
  }
  return acc;
}

function listMods() {
  fs.mkdirSync(modsRoot, { recursive: true });
  let dirNames = [];
  try {
    dirNames = fs.readdirSync(modsRoot, { withFileTypes: true })
      .filter((e) => e.isDirectory() && !e.name.startsWith('.'))
      .map((e) => e.name)
      .sort((a, b) => a.localeCompare(b, undefined, { sensitivity: 'base' }));
  } catch (_) {}

  const orderPath = path.join(modsRoot, 'load_order.txt');
  let ordered = [];
  if (fs.existsSync(orderPath)) {
    const raw = fs.readFileSync(orderPath, 'utf8');
    const seen = new Set();
    let ours = false;
    raw.split(/\r?\n/).forEach((line, idx) => {
      const s = line.trim();
      if (idx === 0 && s.startsWith(MODS_LIST_MARK)) ours = true;
      if (!s) return;
      let on = true;
      let name = s;
      if (s.startsWith('# off:')) {
        on = false;
        name = s.slice(6).trim();
      } else if (s.startsWith('#')) {
        return;
      }
      const match = dirNames.find((d) => d.toLowerCase() === name.toLowerCase());
      if (match && !seen.has(match)) {
        seen.add(match);
        ordered.push({ name: match, on });
      }
    });
    for (const d of dirNames) {
      if (!seen.has(d)) ordered.push({ name: d, on: ours && !d.startsWith('_') });
    }
  } else {
    const enabled = dirNames.filter((n) => !n.startsWith('_')).map((n) => ({ name: n, on: true }));
    const disabled = dirNames.filter((n) => n.startsWith('_')).map((n) => ({ name: n, on: false }));
    ordered = [...enabled, ...disabled];
  }

  // Gather metadata & detect overlapping files between enabled mods
  const fileOwners = new Map();
  const conflictMap = new Map();
  const results = ordered.map((item, idx) => {
    const modDir = path.join(modsRoot, item.name);
    const romfsDir = findModRomfs(modDir);
    const exefsDir = findModExefs(modDir);
    const romfsFiles = romfsDir ? walkFiles(romfsDir) : [];
    const exefsFiles = exefsDir ? walkFiles(exefsDir) : [];
    const hasPatches = exefsFiles.some((f) => /\.(pchtxt|ips)$/i.test(f.rel));
    const totalBytes = [...romfsFiles, ...exefsFiles].reduce((a, f) => a + f.size, 0);

    if (item.on) {
      for (const f of romfsFiles) {
        const key = 'romfs:' + f.rel.toLowerCase();
        if (fileOwners.has(key)) {
          const prev = fileOwners.get(key);
          if (!conflictMap.has(item.name)) conflictMap.set(item.name, new Set());
          if (!conflictMap.has(prev)) conflictMap.set(prev, new Set());
          conflictMap.get(item.name).add(prev);
          conflictMap.get(prev).add(item.name);
        }
        fileOwners.set(key, item.name);
      }
      for (const f of exefsFiles) {
        const key = 'exefs:' + f.rel.toLowerCase();
        if (fileOwners.has(key)) {
          const prev = fileOwners.get(key);
          if (!conflictMap.has(item.name)) conflictMap.set(item.name, new Set());
          if (!conflictMap.has(prev)) conflictMap.set(prev, new Set());
          conflictMap.get(item.name).add(prev);
          conflictMap.get(prev).add(item.name);
        }
        fileOwners.set(key, item.name);
      }
    }

    return {
      name: item.name,
      enabled: item.on,
      order: idx,
      hasRomfs: Boolean(romfsDir && romfsFiles.length),
      hasExefs: Boolean(exefsDir && exefsFiles.length),
      hasPatches,
      fileCount: romfsFiles.length + exefsFiles.length,
      totalBytes,
      conflictsWith: [],
    };
  });

  for (const m of results) {
    if (conflictMap.has(m.name)) {
      m.conflictsWith = [...conflictMap.get(m.name)];
    }
  }
  return results;
}

function saveModOrder(entries) {
  fs.mkdirSync(modsRoot, { recursive: true });
  const lines = [MODS_LIST_MARK];
  for (const e of entries) {
    const name = sanitizeModName(e.name);
    if (!name) continue;
    lines.push(e.enabled ? name : `# off: ${name}`);
  }
  fs.writeFileSync(path.join(modsRoot, 'load_order.txt'), lines.join('\n') + '\n', 'utf8');
  invalidateRomfsCache();
}

let cachedRomfsManifest = null;
let cachedOverlayMap = new Map(); // lower(rel) -> { full, size, rel, mod }

function invalidateRomfsCache() {
  cachedRomfsManifest = null;
  cachedOverlayMap = new Map();
}

function getRomfsManifest() {
  if (cachedRomfsManifest) return cachedRomfsManifest;
  const romfsDir = resolveCaseInsensitive(dataRoot, 'romfs');
  if (!romfsDir) return null;

  const baseMap = new Map(); // lower(rel) -> [rel, size]
  const baseFiles = walkFiles(romfsDir);
  for (const f of baseFiles) {
    baseMap.set(f.rel.toLowerCase(), [f.rel, f.size]);
  }

  // Layer enabled mods in load order (later mod overrides earlier mod)
  const overlayMap = new Map();
  const mods = listMods().filter((m) => m.enabled);
  let modOverrides = 0;
  for (const mod of mods) {
    const rdir = findModRomfs(path.join(modsRoot, mod.name));
    if (!rdir) continue;
    const files = walkFiles(rdir);
    for (const f of files) {
      const key = f.rel.toLowerCase();
      const canonicalRel = baseMap.has(key) ? baseMap.get(key)[0] : f.rel;
      baseMap.set(key, [canonicalRel, f.size]);
      overlayMap.set(key, { full: f.full, size: f.size, rel: canonicalRel, mod: mod.name });
      modOverrides++;
    }
  }

  const files = [...baseMap.values()];
  cachedOverlayMap = overlayMap;
  cachedRomfsManifest = { count: files.length, modOverrides, files };
  return cachedRomfsManifest;
}

function extractZip(zipPath, destDir) {
  return new Promise((resolve, reject) => {
    fs.mkdirSync(destDir, { recursive: true });
    if (process.platform === 'win32') {
      execFile('powershell.exe', [
        '-NoProfile', '-NonInteractive', '-Command',
        `Expand-Archive -LiteralPath '${zipPath.replace(/'/g, "''")}' -DestinationPath '${destDir.replace(/'/g, "''")}' -Force`,
      ], { timeout: 60000 }, (err, _stdout, stderr) => {
        if (err) reject(new Error(stderr || err.message));
        else resolve();
      });
    } else {
      execFile('unzip', ['-o', zipPath, '-d', destDir], { timeout: 60000 }, (err, _stdout, stderr) => {
        if (err) reject(new Error(stderr || err.message));
        else resolve();
      });
    }
  });
}

function getBackgroundFiles() {
  if (!fs.existsSync(bgRoot)) return [];
  try {
    const byStem = new Map();
    for (const n of fs.readdirSync(bgRoot)) {
      const m = /^([1-9]\d*)\.(webp|jpe?g|png)$/i.exec(n);
      if (!m) continue;
      const stem = m[1];
      const ext = m[2].toLowerCase();
      if (!byStem.has(stem) || ext === 'webp') byStem.set(stem, n);
    }
    return [...byStem.keys()]
      .sort((a, b) => Number(a) - Number(b))
      .map((stem) => `/assets/${encodeURIComponent(byStem.get(stem))}`);
  } catch {
    return [];
  }
}

// ---------------------------------------------------------------------------
// HTTP Server
// ---------------------------------------------------------------------------
const server = http.createServer(async (req, res) => {
  try {
    const reqUrl = new URL(req.url || '/', `http://localhost:${port}`);
    const urlPath = decodeURIComponent(reqUrl.pathname);

    if (urlPath === '/favicon.ico') {
      const icon = path.join(bgRoot, 'launcher-icon.png');
      if (fs.existsSync(icon)) return serveFileWithRange(req, res, icon);
      setCoiHeaders(res);
      res.writeHead(204);
      res.end();
      return;
    }

    // ---- Logs ----
    if (urlPath === '/api/log' && req.method === 'POST') {
      const buf = await readBodyBuffer(req, 4 * 1024 * 1024);
      try {
        fs.mkdirSync(buildRoot, { recursive: true });
        const txt = buf.toString('utf8');
        fs.appendFileSync(logFile, txt + (txt.endsWith('\n') ? '' : '\n'), 'utf8');
      } catch (_) {}
      setCoiHeaders(res);
      res.writeHead(204);
      res.end();
      return;
    }

    if (urlPath === '/api/log' && req.method === 'GET') {
      const tailBytes = Math.min(256 * 1024, Math.max(1024, Number(reqUrl.searchParams.get('tail') || 65536)));
      try {
        if (!fs.existsSync(logFile)) return sendText(res, 200, '');
        const st = fs.statSync(logFile);
        const start = Math.max(0, st.size - tailBytes);
        const fd = fs.openSync(logFile, 'r');
        const buf = Buffer.alloc(st.size - start);
        fs.readSync(fd, buf, 0, buf.length, start);
        fs.closeSync(fd);
        return sendText(res, 200, buf.toString('utf8'));
      } catch (e) {
        return sendText(res, 500, String(e));
      }
    }

    if (urlPath === '/api/log/download' && req.method === 'GET') {
      return serveFileWithRange(req, res, logFile, 'browser.log');
    }

    if (urlPath === '/api/log-clear' && req.method === 'POST') {
      try {
        fs.mkdirSync(buildRoot, { recursive: true });
        fs.writeFileSync(logFile, '', 'utf8');
      } catch (_) {}
      setCoiHeaders(res);
      res.writeHead(204);
      res.end();
      return;
    }

    // ---- Status ----
    if (urlPath === '/api/status') {
      const exefsDir = resolveCaseInsensitive(dataRoot, 'exefs');
      const romfsDir = resolveCaseInsensitive(dataRoot, 'romfs');
      const defHtml = defaultHtml();
      const mods = listMods();
      const wasmPath = defHtml ? path.join(buildRoot, defHtml.replace(/\.html$/i, '.wasm')) : null;
      return sendJson(res, 200, {
        buildRoot,
        dataRoot,
        modsRoot,
        configFile,
        saveRoot,
        defaultHtml: defHtml,
        hasBuild: Boolean(defHtml && wasmPath && fs.existsSync(wasmPath)),
        wasmSizeMB: wasmPath && fs.existsSync(wasmPath) ? Number((fs.statSync(wasmPath).size / 1048576).toFixed(1)) : 0,
        hasExeFS: Boolean(exefsDir && fs.existsSync(exefsDir)),
        hasRomFS: Boolean(romfsDir && fs.existsSync(romfsDir)),
        modCount: mods.length,
        activeModCount: mods.filter((m) => m.enabled).length,
        backgrounds: getBackgroundFiles(),
        hasLogo: fs.existsSync(path.join(bgRoot, 'logo.webp')) || fs.existsSync(path.join(bgRoot, 'logo.png')),
      });
    }

    // ---- Config & Patches ----
    if (urlPath === '/api/config' && req.method === 'GET') {
      const raw = readIniRaw();
      return sendJson(res, 200, {
        exists: fs.existsSync(configFile),
        ini: parseIni(raw),
        launcher: readLauncherCfg(),
      });
    }

    if (urlPath === '/api/config' && req.method === 'POST') {
      const body = await readJsonBody(req);
      fs.mkdirSync(buildRoot, { recursive: true });
      if (body.ini && typeof body.ini === 'object') {
        const nextRaw = applyIniUpdates(readIniRaw(), body.ini);
        fs.writeFileSync(configFile, nextRaw, 'utf8');
      }
      const launcher = body.launcher ? writeLauncherCfg(body.launcher) : readLauncherCfg();
      return sendJson(res, 200, {
        ok: true,
        ini: parseIni(readIniRaw()),
        launcher,
      });
    }

    if (urlPath === '/api/config/raw' && req.method === 'GET') {
      return sendText(res, 200, readIniRaw());
    }

    if (urlPath === '/api/config/raw' && req.method === 'POST') {
      const buf = await readBodyBuffer(req, 2 * 1024 * 1024);
      fs.mkdirSync(buildRoot, { recursive: true });
      fs.writeFileSync(configFile, buf.toString('utf8'), 'utf8');
      return sendJson(res, 200, { ok: true, ini: parseIni(readIniRaw()) });
    }

    // ---- Mods ----
    if (urlPath === '/api/mods' && req.method === 'GET') {
      return sendJson(res, 200, { modsRoot, mods: listMods() });
    }

    if (urlPath === '/api/mods/order' && req.method === 'POST') {
      const body = await readJsonBody(req);
      if (!Array.isArray(body.mods)) return sendJson(res, 400, { error: 'Expected { mods: [{name, enabled}] }' });
      saveModOrder(body.mods);
      return sendJson(res, 200, { ok: true, mods: listMods() });
    }

    if (urlPath === '/api/mods/refresh' && req.method === 'POST') {
      invalidateRomfsCache();
      const mf = getRomfsManifest();
      return sendJson(res, 200, {
        ok: true,
        romfsCount: mf ? mf.count : 0,
        modOverrides: mf ? mf.modOverrides : 0,
        mods: listMods(),
      });
    }

    if (urlPath === '/api/mods/exefs' && req.method === 'GET') {
      const mods = listMods().filter((m) => m.enabled);
      const result = [];
      for (const m of mods) {
        const edir = findModExefs(path.join(modsRoot, m.name));
        if (!edir) continue;
        const sourceSub = path.relative(path.join(modsRoot, m.name), edir).replace(/\\/g, '/') || 'exefs';
        const files = walkFiles(edir).map((f) => ({
          rel: f.rel,
          size: f.size,
          url: `/data/mods/${encodeURIComponent(m.name)}/${f.rel.split('/').map(encodeURIComponent).join('/')}`,
          sourceSub,
        }));
        if (files.length) result.push({ name: m.name, sourceSub, files });
      }
      const orderPath = path.join(modsRoot, 'load_order.txt');
      const loadOrder = fs.existsSync(orderPath) ? fs.readFileSync(orderPath, 'utf8') : '';
      return sendJson(res, 200, { loadOrder, mods: result });
    }

    // Upload a single file into mods/<modName>/<relPath> (folder drag/drop)
    if (urlPath === '/api/mods/upload-file' && req.method === 'POST') {
      const modName = sanitizeModName(reqUrl.searchParams.get('mod'));
      const rel = sanitizeRelPath(reqUrl.searchParams.get('path'));
      if (!modName || !rel) return sendJson(res, 400, { error: 'Invalid mod name or path' });
      const target = path.resolve(path.join(modsRoot, modName, rel));
      if (!isInside(path.join(modsRoot, modName), target)) return sendJson(res, 403, { error: 'Forbidden path' });
      const buf = await readBodyBuffer(req, 128 * 1024 * 1024);
      fs.mkdirSync(path.dirname(target), { recursive: true });
      fs.writeFileSync(target, buf);
      invalidateRomfsCache();
      return sendJson(res, 200, { ok: true, mod: modName, path: rel, size: buf.length });
    }

    // Upload and extract a .zip mod archive into mods/<modName>/
    if (urlPath === '/api/mods/upload-zip' && req.method === 'POST') {
      const modName = sanitizeModName(reqUrl.searchParams.get('name') || 'uploaded_mod');
      if (!modName) return sendJson(res, 400, { error: 'Invalid mod name' });
      const buf = await readBodyBuffer(req, 256 * 1024 * 1024);
      if (!buf.length) return sendJson(res, 400, { error: 'Empty zip payload' });
      fs.mkdirSync(modsRoot, { recursive: true });
      const tmpZip = path.join(modsRoot, `.tmp-${Date.now()}.zip`);
      const destDir = path.join(modsRoot, modName);
      try {
        fs.writeFileSync(tmpZip, buf);
        await extractZip(tmpZip, destDir);
      } finally {
        try { fs.unlinkSync(tmpZip); } catch (_) {}
      }
      invalidateRomfsCache();
      return sendJson(res, 200, { ok: true, mod: modName, mods: listMods() });
    }

    if (urlPath.startsWith('/api/mods/') && req.method === 'DELETE') {
      const rawName = urlPath.slice('/api/mods/'.length);
      const modName = sanitizeModName(rawName);
      if (!modName) return sendJson(res, 400, { error: 'Invalid mod name' });
      const target = path.resolve(path.join(modsRoot, modName));
      if (!isInside(modsRoot, target) || target === path.resolve(modsRoot)) {
        return sendJson(res, 403, { error: 'Forbidden' });
      }
      if (!fs.existsSync(target)) return sendJson(res, 404, { error: 'Mod not found' });
      fs.rmSync(target, { recursive: true, force: true });
      invalidateRomfsCache();
      return sendJson(res, 200, { ok: true, mods: listMods() });
    }

    // ---- Saves ----
    if (urlPath === '/api/saves' && req.method === 'GET') {
      fs.mkdirSync(saveRoot, { recursive: true });
      const files = walkFiles(saveRoot).map((f) => ({ rel: f.rel, size: f.size }));
      return sendJson(res, 200, { saveRoot, files });
    }

    if (urlPath.startsWith('/api/saves/download/') && req.method === 'GET') {
      const rel = sanitizeRelPath(urlPath.slice('/api/saves/download/'.length));
      if (!rel) return sendText(res, 400, 'Invalid path');
      const full = path.resolve(path.join(saveRoot, rel));
      if (!isInside(saveRoot, full)) return sendText(res, 403, 'Forbidden');
      return serveFileWithRange(req, res, full, path.basename(full));
    }

    if (urlPath === '/api/saves/upload' && req.method === 'POST') {
      const rel = sanitizeRelPath(reqUrl.searchParams.get('path'));
      if (!rel) return sendJson(res, 400, { error: 'Invalid save path' });
      const full = path.resolve(path.join(saveRoot, rel));
      if (!isInside(saveRoot, full)) return sendJson(res, 403, { error: 'Forbidden' });
      const buf = await readBodyBuffer(req, 64 * 1024 * 1024);
      fs.mkdirSync(path.dirname(full), { recursive: true });
      fs.writeFileSync(full, buf);
      return sendJson(res, 200, { ok: true, path: rel, size: buf.length });
    }

    // ---- ExeFS & RomFS Manifest ----
    if (urlPath === '/api/exefs') {
      const exefsDir = resolveCaseInsensitive(dataRoot, 'exefs');
      if (!exefsDir) return sendJson(res, 404, { error: 'ExeFS folder not found', dataRoot });
      const files = fs.readdirSync(exefsDir)
        .map((name) => {
          const p = path.join(exefsDir, name);
          const st = fs.statSync(p);
          return st.isFile() ? { name, size: st.size, url: `/data/exefs/${encodeURIComponent(name)}` } : null;
        })
        .filter(Boolean);
      return sendJson(res, 200, { files });
    }

    if (urlPath === '/api/romfs-manifest') {
      const manifest = getRomfsManifest();
      if (!manifest) return sendJson(res, 404, { error: 'RomFS folder not found', dataRoot });
      return sendJson(res, 200, manifest);
    }

    if (urlPath === '/api/romfs-manifest.txt') {
      const manifest = getRomfsManifest();
      if (!manifest) return sendText(res, 404, 'RomFS folder not found');
      const lines = manifest.files.map(([r, sz]) => `${sz}\t${r}`).join('\n') + '\n';
      return sendText(res, 200, lines);
    }

    // ---- Mod ExeFS file serving ----
    if (urlPath.startsWith('/data/mods/')) {
      const rest = urlPath.slice('/data/mods/'.length);
      const slash = rest.indexOf('/');
      if (slash <= 0) return sendText(res, 404, 'Not found');
      const modName = sanitizeModName(rest.slice(0, slash));
      const rel = sanitizeRelPath(rest.slice(slash + 1));
      if (!modName || !rel) return sendText(res, 400, 'Invalid path');
      const edir = findModExefs(path.join(modsRoot, modName));
      if (!edir) return sendText(res, 404, 'Mod exefs not found');
      const full = resolveCaseInsensitive(edir, rel);
      if (!full) return sendText(res, 404, 'Mod file not found');
      return serveFileWithRange(req, res, full);
    }

    // ---- Game Data (with virtual RomFS mod overlay!) ----
    if (urlPath.startsWith('/data/')) {
      const rel = urlPath.slice('/data/'.length);
      if (/^romfs\//i.test(rel)) {
        const romRel = rel.slice('romfs/'.length);
        getRomfsManifest(); // ensure overlay map is initialized
        const hit = cachedOverlayMap.get(romRel.replace(/\\/g, '/').toLowerCase());
        if (hit && fs.existsSync(hit.full)) {
          return serveFileWithRange(req, res, hit.full);
        }
      }
      const full = resolveCaseInsensitive(dataRoot, rel);
      if (!full) return sendText(res, 404, 'Data file not found');
      return serveFileWithRange(req, res, full);
    }

    // ---- Launcher UI & assets ----
    if (urlPath === '/' || urlPath === '/launcher' || urlPath === '/launcher/') {
      return serveFileWithRange(req, res, path.join(__dirname, 'launcher.html'));
    }
    if (urlPath === '/launcher/launcher.css' || urlPath === '/launcher.css') {
      return serveFileWithRange(req, res, path.join(__dirname, 'launcher.css'));
    }
    if (urlPath === '/launcher/launcher.js' || urlPath === '/launcher.js') {
      return serveFileWithRange(req, res, path.join(__dirname, 'launcher.js'));
    }
    if (urlPath.startsWith('/assets/')) {
      const name = urlPath.slice('/assets/'.length);
      const full = path.resolve(path.join(bgRoot, name));
      if (!isInside(bgRoot, full)) return sendText(res, 403, 'Forbidden');
      return serveFileWithRange(req, res, full);
    }

    // ---- Game Runner (/play or direct build-wasm/*) ----
    if (urlPath === '/play' || urlPath === '/play/') {
      const def = defaultHtml();
      if (!def) return sendText(res, 404, 'No Wasm build found in ' + buildRoot);
      return serveFileWithRange(req, res, path.join(buildRoot, def));
    }

    const rel = urlPath.replace(/^\/+/, '');
    const full = path.resolve(path.join(buildRoot, rel));
    if (!isInside(buildRoot, full)) return sendText(res, 403, 'Forbidden');
    return serveFileWithRange(req, res, full);
  } catch (err) {
    console.error('[server] error:', err);
    return sendJson(res, 500, { error: String(err && err.message || err) });
  }
});

server.listen(port, () => {
  console.log(`MHGURecomp Web Launcher & COI Server: http://localhost:${port}/`);
  console.log(`  play  : http://localhost:${port}/play`);
  console.log(`  build : ${buildRoot} (default: ${defaultHtml() || 'missing'})`);
  console.log(`  data  : ${dataRoot} (served at /data/ with Range 206 + mod overlay)`);
  console.log(`  mods  : ${modsRoot}`);
  console.log(`  ini   : ${configFile}`);
});
