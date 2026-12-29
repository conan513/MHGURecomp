#!/usr/bin/env python3
"""Build script for MHGURecomp WebAssembly (wasm64) + WebGPU.

Compiles the runtime, WebGPU NVN backend, and lifted game code (generated/)
into build-wasm/mhgurecomp-full.{html,js,wasm} using Emscripten.

Usage:
  python wasm/build-wasm.py                    # incremental full build + link
  python wasm/build-wasm.py --runtime-only     # only recompile runtime/webgpu, then relink
  python wasm/build-wasm.py --clean            # wipe obj-wasm/ before building
  python wasm/build-wasm.py --jobs 8           # override parallel worker count
  python wasm/build-wasm.py --game /path/data  # run tools/gen.py if generated/ is missing
  python wasm/build-wasm.py --no-link          # compile objects only
"""

import argparse
import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

RUNTIME_EXCLUDES = {
    "runtime/engine_module.c",
    "runtime/forge_imgui.c",
    "runtime/hle/movie.c",
    "runtime/net/discord.c",
    "runtime/net/ldn.c",
    "runtime/net/room.c",
    "runtime/net/roomsrv.c",
    "runtime/net/ryuldn.c",
    "runtime/net/ryusrv_log.c",
    "runtime/platform/android.c",
    "runtime/platform/linux.c",
    "runtime/platform/linux_glibc.c",
    "runtime/platform/linux_sdl.c",
    "runtime/platform/windows.c",
}

COMMON_FLAGS = [
    "-m64",
    "-pthread",
    "-fwasm-exceptions",
    "-sSUPPORT_LONGJMP=wasm",
]

RUNTIME_FLAGS = [
    "-O2",
    *COMMON_FLAGS,
    "-DMHGU_WASM=1",
    "-DMHGU_WASM_NO_IMGUI=1",
    "-DMHGU_STATIC_GAMELIB=1",
    "-Iruntime",
    "-Iruntime/nvn",
    "-Iruntime/nvn/maxwell",
    "--use-port=sdl3",
    "--use-port=emdawnwebgpu",
    "-sUSE_ZLIB=1",
    "-Wno-unused-function",
    "-Wno-unused-variable",
]

GEN_FLAGS = [
    "-Os",
    "-fno-strict-aliasing",
    "-ffp-contract=off",
    "-fno-math-errno",
    "-Wno-return-type",
    "-Wno-unused-label",
    "-Wno-parentheses-equality",
    "-Wno-unused-value",
    "-Wno-unknown-attributes",
    "-fvisibility=hidden",
    "-fPIC",
    *COMMON_FLAGS,
    '-DGAMELIB_ID="dev"',
    "-Iruntime",
]

LINK_FLAGS = [
    *COMMON_FLAGS,
    "--use-port=sdl3",
    "--use-port=emdawnwebgpu",
    "-sUSE_ZLIB=1",
    "-sPTHREAD_POOL_SIZE=32",
    "-sALLOW_MEMORY_GROWTH=1",
    "-sINITIAL_MEMORY=268435456",
    "-sMAXIMUM_MEMORY=6442450944",
    "-sSTACK_SIZE=16777216",
    "-sPROXY_TO_PTHREAD=1",
    "-sOFFSCREENCANVAS_SUPPORT=1",
    "-sOFFSCREENCANVASES_TO_PTHREAD=#canvas",
    "-sEXIT_RUNTIME=0",
    "-sASSERTIONS=0",
    "-sENVIRONMENT=web,worker",
    '-sEXPORTED_FUNCTIONS=["_main","_malloc","_free"]',
    '-sEXPORTED_RUNTIME_METHODS=["FS","ENV","callMain","addRunDependency","removeRunDependency"]',
    "--shell-file",
    "wasm/index.html",
]


def setup_emscripten_env() -> tuple[str, str]:
    """Locate emcc/em++ via PATH, EMSDK env var, or common install directories."""
    emcc = shutil.which("emcc")
    emxx = shutil.which("em++")
    if emcc and emxx:
        return emcc, emxx

    candidates = []
    if os.environ.get("EMSDK"):
        candidates.append(Path(os.environ["EMSDK"]))
    candidates.extend([
        Path("C:/emsdk"),
        Path.home() / "emsdk",
        Path("/opt/emsdk"),
    ])

    for root in candidates:
        em_dir = root / "upstream" / "emscripten"
        if not em_dir.is_dir():
            continue
        extra_paths = [str(root), str(em_dir)]
        py_matches = sorted(root.glob("python/*/*python*"))
        if py_matches:
            py_exe = next((p for p in py_matches if p.is_file() and p.name in ("python.exe", "python3", "python")), None)
            if py_exe:
                os.environ.setdefault("EMSDK_PYTHON", str(py_exe))
                extra_paths.append(str(py_exe.parent))
        node_matches = sorted(root.glob("node/*/bin/node")) + sorted(root.glob("node/*/node.exe"))
        if node_matches:
            os.environ.setdefault("EMSDK_NODE", str(node_matches[-1]))
            extra_paths.append(str(node_matches[-1].parent))

        os.environ["EMSDK"] = str(root).replace("\\", "/")
        os.environ["PATH"] = os.pathsep.join(extra_paths) + os.pathsep + os.environ.get("PATH", "")

        emcc = shutil.which("emcc")
        emxx = shutil.which("em++")
        if emcc and emxx:
            return emcc, emxx

    sys.exit(
        "[ERROR] Emscripten (emcc/em++) not found.\n"
        "Install emsdk and either run emsdk_env or set EMSDK=/path/to/emsdk."
    )


def find_runtime_sources() -> list[str]:
    srcs = []
    for path in sorted(ROOT.glob("runtime/**/*.c")):
        rel = path.relative_to(ROOT).as_posix()
        if rel in RUNTIME_EXCLUDES:
            continue
        if rel.startswith("runtime/nvn/vulkan/"):
            continue
        srcs.append(rel)
    return srcs


def find_gen_sources() -> list[str]:
    gen_main = sorted(p.replace("\\", "/") for p in glob.glob(str(ROOT / "generated/main/*.c")))
    gen_sdk = sorted(p.replace("\\", "/") for p in glob.glob(str(ROOT / "generated/sdk/*.c")))
    srcs = [Path(p).relative_to(ROOT).as_posix() for p in (gen_main + gen_sdk)]
    if srcs:
        srcs.append("tools/gamelib_entry.c")
    return srcs


def run_codegen(game_dir: Path) -> None:
    exefs = None
    for name in ("exefs", "ExeFS"):
        cand = game_dir / name
        if (cand / "main").is_file() and (cand / "sdk").is_file():
            exefs = cand
            break
    if not exefs:
        sys.exit(f"[ERROR] Missing exefs/main and exefs/sdk in {game_dir}")
    print(f"Generating C code from {exefs} ...", flush=True)
    cmd = [sys.executable, "tools/gen.py", str(exefs), "generated"]
    r = subprocess.run(cmd, cwd=ROOT)
    if r.returncode != 0:
        sys.exit(f"[ERROR] tools/gen.py failed with exit code {r.returncode}")


def obj_path(subdir: str, rel_src: str) -> Path:
    return ROOT / "obj-wasm" / subdir / (rel_src[:-2].replace("/", "_") + ".o")


def is_up_to_date(src_rel: str, out: Path, extra_deps: list[Path] | None = None) -> bool:
    if not out.exists():
        return False
    out_mtime = out.stat().st_mtime
    if out_mtime < (ROOT / src_rel).stat().st_mtime:
        return False
    if extra_deps:
        for dep in extra_deps:
            if dep.exists() and out_mtime < dep.stat().st_mtime:
                return False
    return True


def compile_batch(label: str, emcc: str, srcs: list[str], subdir: str, flags: list[str], workers: int,
                  extra_deps: list[Path] | None = None) -> list[Path]:
    t0 = time.time()
    print(f"[{label}] Compiling {len(srcs)} files with {workers} workers...", flush=True)

    def task(rel: str) -> tuple[str, int, bool, str]:
        out = obj_path(subdir, rel)
        out.parent.mkdir(parents=True, exist_ok=True)
        if is_up_to_date(rel, out, extra_deps):
            return rel, 0, True, ""
        r = subprocess.run([emcc, *flags, "-c", rel, "-o", out.relative_to(ROOT).as_posix()],
                           cwd=ROOT, capture_output=True, text=True)
        err = ""
        if r.returncode != 0:
            lines = [ln for ln in (r.stderr or "").splitlines() if "error:" in ln or "fatal error:" in ln]
            err = "\n  ".join((lines or (r.stderr or "").splitlines())[:8])
        return rel, r.returncode, False, err

    ok = fail = cached = 0
    fails: list[tuple[str, str]] = []
    step = max(1, min(50, len(srcs)))
    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as ex:
        for i, (rel, rc, sk, err) in enumerate(ex.map(task, srcs), 1):
            if rc == 0:
                ok += 1
                if sk:
                    cached += 1
            else:
                fail += 1
                fails.append((rel, err))
            if i % step == 0 or i == len(srcs):
                print(f"  [{i}/{len(srcs)}] ok={ok} (cached={cached}) fail={fail} elapsed={time.time() - t0:.1f}s",
                      flush=True)

    objs = [obj_path(subdir, s) for s in srcs]
    total_mb = sum(o.stat().st_size for o in objs if o.exists()) / (1024 * 1024)
    print(f"[{label}] DONE: ok={ok} fail={fail} size={total_mb:.1f} MB time={time.time() - t0:.1f}s", flush=True)
    if fail:
        for rel, err in fails[:20]:
            print(f"FAIL {rel}:\n  {err}", flush=True)
        sys.exit(1)
    return objs


def bump_cache_bust(html_path: Path) -> None:
    if not html_path.is_file():
        return
    ts = int(time.time())
    text = html_path.read_text(encoding="utf-8")
    updated, n = re.subn(r"\?v=\d+", f"?v={ts}", text)
    if n:
        html_path.write_text(updated, encoding="utf-8")
        print(f"  cache-bust: {html_path.name} -> ?v={ts}", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description="Build MHGURecomp for WebAssembly (wasm64) + WebGPU.")
    parser.add_argument("--runtime-only", action="store_true", help="Skip scanning/recompiling generated/ sources.")
    parser.add_argument("--clean", action="store_true", help="Remove obj-wasm/ before building.")
    parser.add_argument("--no-link", action="store_true", help="Compile object files without linking.")
    parser.add_argument("--jobs", "-j", type=int, default=0, help="Number of parallel compiler jobs.")
    parser.add_argument("--game", type=Path, default=None, help="Game dump directory containing exefs/ (for codegen).")
    parser.add_argument("--out", default="mhgurecomp-full", help="Output base name in build-wasm/ (default: mhgurecomp-full).")
    args = parser.parse_args()

    os.chdir(ROOT)
    emcc, emxx = setup_emscripten_env()
    print(f"Using Emscripten: {emcc}", flush=True)

    if args.clean and (ROOT / "obj-wasm").exists():
        print("Cleaning obj-wasm/ ...", flush=True)
        shutil.rmtree(ROOT / "obj-wasm")

    workers = args.jobs if args.jobs > 0 else min(12, max(4, os.cpu_count() or 8))

    gen_srcs = find_gen_sources()
    if not gen_srcs:
        if args.game:
            run_codegen(args.game)
            gen_srcs = find_gen_sources()
        else:
            sys.exit(
                "[ERROR] generated/main and generated/sdk are missing.\n"
                "Run with --game /path/to/data (folder containing exefs/main and exefs/sdk) or run tools/gen.py first."
            )

    rt_srcs = find_runtime_sources()
    wgpu_hdr = [ROOT / "runtime/nvn/webgpu/wgpu_internal.h"]
    rt_objs = compile_batch("runtime", emcc, rt_srcs, "sweep", RUNTIME_FLAGS, workers, extra_deps=wgpu_hdr)

    if args.runtime_only:
        gen_objs = [obj_path("gen", s) for s in gen_srcs]
        missing = [o for o in gen_objs if not o.exists()]
        if missing:
            print(f"[gen] {len(missing)} missing generated object(s); compiling all generated sources...", flush=True)
            gen_objs = compile_batch("gen", emcc, gen_srcs, "gen", GEN_FLAGS, workers)
    else:
        gen_objs = compile_batch("gen", emcc, gen_srcs, "gen", GEN_FLAGS, workers)

    if args.no_link:
        return

    out_dir = ROOT / "build-wasm"
    out_dir.mkdir(parents=True, exist_ok=True)
    rsp = ROOT / "obj-wasm" / "full_link.rsp"
    with rsp.open("w", encoding="utf-8") as f:
        for o in rt_objs + gen_objs:
            f.write(o.relative_to(ROOT).as_posix() + "\n")

    out_html = out_dir / f"{args.out}.html"
    print(f"[link] Linking {out_html.relative_to(ROOT)} ...", flush=True)
    t0 = time.time()
    cmd = [emxx, *LINK_FLAGS, "-o", out_html.relative_to(ROOT).as_posix(), "@" + rsp.relative_to(ROOT).as_posix()]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"[link] FAILED (exit {r.returncode}):\n{(r.stderr or '')[:4000]}", flush=True)
        sys.exit(r.returncode)

    print(f"[link] OK in {time.time() - t0:.1f}s", flush=True)
    for ext in (".html", ".js", ".wasm"):
        p = out_dir / f"{args.out}{ext}"
        if p.exists():
            print(f"  {p.name}: {p.stat().st_size / (1024 * 1024):.2f} MB", flush=True)

    # Keep cache-bust query version fresh if present in generated HTML.
    bump_cache_bust(out_html)
    print("\nRun server with:\n  node wasm/coi-server.mjs 8080 build-wasm /path/to/data", flush=True)


if __name__ == "__main__":
    main()
