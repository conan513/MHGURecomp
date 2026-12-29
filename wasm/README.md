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

## Run

```bash
node wasm/coi-server.mjs 8080 build-wasm /path/to/MHGU/data
```

Open `http://localhost:8080/mhgurecomp-full.html` in a Chromium-based browser with **WebGPU** and **WebAssembly Memory64** enabled.

Notes:
- `coi-server.mjs` serves `Cross-Origin-Opener-Policy: same-origin` and `Cross-Origin-Embedder-Policy: require-corp` headers (required for `SharedArrayBuffer` / `-pthread`), plus HTTP Range `206` support for `romfs` and `.mp4` cutscenes.
- Cutscenes are played natively via HTML5 `<video>` overlay.
- Redirected `#canvas.requestFullscreen` keeps fullscreen active across cutscene playback.
