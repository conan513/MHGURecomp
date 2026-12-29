# MHGURecomp — Wasm64 / WebGPU

Native WebAssembly (`wasm64`) + WebGPU port of MHGURecomp.

## Prerequisites

- **Emscripten SDK (`emsdk`)** installed (e.g. `C:\emsdk` on Windows, `~/emsdk` or `/opt/emsdk` on Linux/macOS, or set `EMSDK`).
- **Python 3.10+**
- **Node.js 22+** (to serve `build-wasm/` with COOP/COEP headers)
- Your own legally dumped MHGU game files (`exefs/` and `romfs/`)

## Build

Windows:
```cmd
build-wasm.bat --game E:\MHGU\data
```

Linux / macOS:
```bash
./build-wasm.sh --game /path/to/MHGU/data
```

Incremental runtime/WebGPU-only rebuild (after editing `runtime/nvn/webgpu/*`):
```cmd
build-wasm.bat --runtime-only
```

Other options: `--clean`, `--jobs N`, `--no-link`, `--out NAME`.

Output is written to `build-wasm/mhgurecomp-full.{html,js,wasm}`.

## Run (Web Launcher & COI Server)

```bash
node wasm/coi-server.mjs 8080 build-wasm /path/to/MHGU/data [modsDir]
```

Open **`http://localhost:8080/`** in a Chromium-based browser with **WebGPU** and **WebAssembly Memory64** enabled.

Endpoints:
- `/` — Web Launcher UI (quick presets, graphics/audio/controls, recomp & custom patches, mod manager, raw `mhgurecomp.ini` editor, saves, live browser log)
- `/play` — Game runner shell (`build-wasm/mhgurecomp-full.html` or `mhgurecomp.html`) with `← Launcher`, collapsible Log panel, and fullscreen toggle
- `/api/status` — Server paths, build/data checks, WebGPU background list, mod counts
- `/api/config`, `/api/config/raw` — Comment-preserving `mhgurecomp.ini` updater + `wasm-launcher.json`
- `/api/mods`, `/api/mods/order`, `/api/mods/refresh`, `/api/mods/exefs`, `/api/mods/upload-zip`, `/api/mods/upload-file`, `DELETE /api/mods/:name`
- `/api/saves`, `/api/saves/download/*`, `/api/saves/upload`
- `/api/log`, `/api/log/download`, `/api/log-clear`

Notes:
- `coi-server.mjs` serves `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` headers (required for `SharedArrayBuffer` / `-pthread`), plus HTTP Range `206` support for `romfs` and `.mp4` cutscenes.
- **Mod overlay:** Enabled mods in `mods/load_order.txt` (compatible with `runtime/modorder.c`) are layered into `/api/romfs-manifest(.txt)` and `/data/romfs/*` (later mod overrides earlier mod). Mod `exefs/` files (`.pchtxt`, `.ips`, `subsdk*`) are preloaded into MEMFS at `/mhgu/mods/`.
- **Web Launcher patches (`wasm-launcher.json`):** `keepFullscreenOnMovie`, `autoFullscreenOnPlay`, `skipIntroMovies`, `showLogByDefault`, `startMuted`, `openInNewTab`.
- Cutscenes are played natively via HTML5 `<video>` overlay.
- Redirected `#canvas.requestFullscreen` keeps fullscreen active across cutscene playback.
