// Zero-dependency HTTP server for MHGURecomp Wasm/WebGPU with:
//   - COOP/COEP headers required by SharedArrayBuffer (Emscripten -pthread)
//   - /data/* serving E:\MHGU\data (case-insensitive segments + HTTP Range 206)
//   - /api/exefs and /api/status JSON endpoints
//
// Usage:
//   node wasm/coi-server.mjs [port] [buildDir] [dataDir]
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const port = Number(process.argv[2] || process.env.PORT || 8080);
const buildRoot = path.resolve(process.argv[3] || path.join(__dirname, '..', 'build-wasm'));
const dataRoot = path.resolve(process.argv[4] || process.env.MHGU_DATA_DIR || 'E:\\MHGU\\data');

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.wasm': 'application/wasm',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.png': 'image/png',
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

// Case-insensitive path resolution inside rootDir so /data/exefs/main finds ExeFS/main.
function resolveCaseInsensitive(rootDir, relPath) {
  const parts = relPath.split('/').filter((p) => p && p !== '.');
  let cur = rootDir;
  for (const part of parts) {
    if (part === '..') return null;
    const direct = path.join(cur, part);
    if (fs.existsSync(direct)) {
      cur = direct;
      continue;
    }
    let entries;
    try {
      entries = fs.readdirSync(cur);
    } catch {
      return null;
    }
    const lower = part.toLowerCase();
    const match = entries.find((e) => e.toLowerCase() === lower);
    if (!match) return null;
    cur = path.join(cur, match);
  }
  const resolved = path.resolve(cur);
  if (!resolved.startsWith(path.resolve(rootDir))) return null;
  return resolved;
}

function serveFileWithRange(req, res, fullPath) {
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
  return fs.existsSync(full) ? 'mhgurecomp-full.html' : 'mhgurecomp.html';
}

let cachedRomfsManifest = null;
function getRomfsManifest() {
  if (cachedRomfsManifest) return cachedRomfsManifest;
  const romfsDir = resolveCaseInsensitive(dataRoot, 'romfs');
  if (!romfsDir) return null;
  const files = [];
  function walk(dir, rel) {
    let entries;
    try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return; }
    for (const e of entries) {
      const full = path.join(dir, e.name);
      const r = rel ? rel + '/' + e.name : e.name;
      if (e.isDirectory()) walk(full, r);
      else if (e.isFile()) {
        try { files.push([r, fs.statSync(full).size]); } catch {}
      }
    }
  }
  walk(romfsDir, '');
  cachedRomfsManifest = { count: files.length, files };
  return cachedRomfsManifest;
}

const logFile = path.join(buildRoot, 'browser.log');

const server = http.createServer((req, res) => {
  const urlPath = decodeURIComponent((req.url || '/').split('?')[0]);

  if (urlPath === '/favicon.ico') {
    setCoiHeaders(res);
    res.writeHead(204);
    res.end();
    return;
  }

  if (urlPath === '/api/log' && req.method === 'POST') {
    let body = '';
    req.on('data', (chunk) => { body += chunk; });
    req.on('end', () => {
      try {
        fs.mkdirSync(buildRoot, { recursive: true });
        fs.appendFileSync(logFile, body + (body.endsWith('\n') ? '' : '\n'), 'utf8');
      } catch (_) {}
      setCoiHeaders(res);
      res.writeHead(204);
      res.end();
    });
    return;
  }

  if (urlPath === '/api/log-clear' && req.method === 'POST') {
    try { fs.writeFileSync(logFile, '', 'utf8'); } catch (_) {}
    setCoiHeaders(res);
    res.writeHead(204);
    res.end();
    return;
  }

  if (urlPath === '/api/status') {
    const exefsDir = resolveCaseInsensitive(dataRoot, 'exefs');
    const romfsDir = resolveCaseInsensitive(dataRoot, 'romfs');
    return sendJson(res, 200, {
      buildRoot,
      dataRoot,
      defaultHtml: defaultHtml(),
      hasExeFS: Boolean(exefsDir && fs.existsSync(exefsDir)),
      hasRomFS: Boolean(romfsDir && fs.existsSync(romfsDir)),
    });
  }

  if (urlPath === '/api/exefs') {
    const exefsDir = resolveCaseInsensitive(dataRoot, 'exefs');
    if (!exefsDir) return sendJson(res, 404, { error: 'ExeFS folder not found', dataRoot });
    try {
      const files = fs.readdirSync(exefsDir)
        .map((name) => {
          const p = path.join(exefsDir, name);
          const st = fs.statSync(p);
          return st.isFile() ? { name, size: st.size, url: `/data/exefs/${encodeURIComponent(name)}` } : null;
        })
        .filter(Boolean);
      return sendJson(res, 200, { files });
    } catch (e) {
      return sendJson(res, 500, { error: String(e) });
    }
  }

  if (urlPath === '/api/romfs-manifest') {
    const manifest = getRomfsManifest();
    if (!manifest) return sendJson(res, 404, { error: 'RomFS folder not found', dataRoot });
    return sendJson(res, 200, manifest);
  }

  if (urlPath === '/api/romfs-manifest.txt') {
    const manifest = getRomfsManifest();
    if (!manifest) {
      setCoiHeaders(res);
      res.writeHead(404);
      res.end('RomFS folder not found');
      return;
    }
    const lines = manifest.files.map(([r, sz]) => `${sz}\t${r}`).join('\n') + '\n';
    setCoiHeaders(res);
    res.writeHead(200, {
      'Content-Type': 'text/plain; charset=utf-8',
      'Content-Length': Buffer.byteLength(lines),
    });
    res.end(lines);
    return;
  }

  if (urlPath.startsWith('/data/')) {
    const rel = urlPath.slice('/data/'.length);
    const full = resolveCaseInsensitive(dataRoot, rel);
    if (!full) {
      setCoiHeaders(res);
      res.writeHead(404);
      res.end('Data file not found');
      return;
    }
    return serveFileWithRange(req, res, full);
  }

  const rel = urlPath === '/' ? defaultHtml() : urlPath.replace(/^\/+/, '');
  const full = path.resolve(path.join(buildRoot, rel));
  if (!full.startsWith(buildRoot)) {
    setCoiHeaders(res);
    res.writeHead(403);
    res.end('Forbidden');
    return;
  }
  return serveFileWithRange(req, res, full);
});

server.listen(port, () => {
  console.log(`MHGURecomp Wasm server listening at http://localhost:${port}/`);
  console.log(`  build : ${buildRoot} (default: ${defaultHtml()})`);
  console.log(`  data  : ${dataRoot} (served at /data/ with Range 206 + COOP/COEP)`);
});
