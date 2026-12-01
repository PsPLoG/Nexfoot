#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Render the Nexfoot display on the PC from the real firmware display code.

Compiles apps/.../md400_display.c with host stubs (tools/display_sim), runs each
scenario in tools/display_sim/scenarios.c and writes PNGs plus index.html.

  python tools/display_sim.py                 # build + render every scenario
  python tools/display_sim.py perform play    # only these scenarios
  python tools/display_sim.py --watch         # re-render when sources change
  python tools/display_sim.py --serve 8765    # also serve the gallery over HTTP

Windows needs Visual Studio Build Tools (cl.exe). Elsewhere, cc/gcc/clang is used.
"""
import argparse
import functools
import http.server
import itertools
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIM = ROOT / "tools" / "display_sim"
APP = ROOT / "apps" / "spp_and_le" / "examples" / "trans_data"
OUT = SIM / "build"
SOURCES = [SIM / "sim.c", SIM / "scenarios.c", APP / "md400_display.c",
           APP / "gt1000_proto.c", APP / "md400_art.c"]
WATCH = SOURCES + [APP / "md400_display.h", APP / "nexfoot_ui.h", APP / "gt1000_proto.h",
                   APP / "md400_art.h", SIM / "sim_scenarios.h", SIM / "include" / "sim_sdk.h"]
EXE = OUT / ("nexfoot_display_sim.exe" if os.name == "nt" else "nexfoot_display_sim")


def build() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    lock = OUT / ".build.lock"
    for _ in range(600):  # another run (e.g. --watch) may be building
        try:
            fd = os.open(lock, os.O_CREAT | os.O_EXCL)
            break
        except FileExistsError:
            if time.time() - lock.stat().st_mtime > 120:
                lock.unlink(missing_ok=True)
            time.sleep(0.1)
    else:
        raise RuntimeError("display emulator build is locked")
    try:
        _build()
    finally:
        os.close(fd)
        lock.unlink(missing_ok=True)


def _build() -> None:
    if os.name == "nt":
        cmd = ["cmd", "/c", str(SIM / "build.bat"), str(OUT)]
    else:
        cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            sys.exit("no C compiler found (set CC)")
        cmd = [cc, "-std=c11", "-O1", "-w", f"-I{SIM / 'include'}", f"-I{APP}",
               "-o", str(EXE), *map(str, SOURCES)]
    result = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
    errors = [line for line in (result.stdout + result.stderr).splitlines()
              if " error " in line or "error:" in line or "fatal" in line.lower()]
    if result.returncode != 0 or not EXE.exists():
        print("\n".join(errors) or result.stdout + result.stderr)
        raise RuntimeError("display emulator build failed")


def scenarios() -> list[tuple[str, str]]:
    out = subprocess.run([str(EXE), "--list"], capture_output=True, text=True, check=True).stdout
    return [tuple(line.split("\t", 1)) for line in out.splitlines() if "\t" in line]


def bmp_pixels(bmp: Path) -> tuple[int, int, list[bytes]]:
    data = bmp.read_bytes()
    offset, width, height = struct.unpack_from("<I", data, 10)[0], *struct.unpack_from("<ii", data, 18)
    stride = (width * 3 + 3) & ~3
    rows = []
    for y in range(abs(height)):
        src = height - 1 - y if height > 0 else y
        line = data[offset + src * stride: offset + src * stride + width * 3]
        rgb = bytearray(width * 3)
        rgb[0::3], rgb[1::3], rgb[2::3] = line[2::3], line[1::3], line[0::3]
        rows.append(bytes(rgb))
    return width, abs(height), rows


def write_png(png: Path, width: int, height: int, rows: list[bytes], alpha: bool = False) -> None:
    def chunk(tag: bytes, body: bytes) -> bytes:
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))

    header = struct.pack(">IIBBBBB", width, height, 8, 6 if alpha else 2, 0, 0, 0)
    pixels = b"".join(b"\x00" + row for row in rows)
    png.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                    + chunk(b"IDAT", zlib.compress(pixels, 9)) + chunk(b"IEND", b""))


def render_studio_template() -> None:
    """Capture the base screen and the display pixels drawn above custom artwork."""
    build()
    template = []
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        bmp = Path(tmp) / "frame.bmp"
        # Row order matches the mode and style option values in Image Studio.
        for mode, style in itertools.product(("midi", "gtx"), ("auto", "minimal", "classic", "clear")):
            captures = []
            for art in ("base", "black", "white"):
                subprocess.run([str(EXE), str(bmp), "--studio-frame", mode, style, art], check=True)
                width, height, rows = bmp_pixels(bmp)
                if (width, height) != (320, 176):
                    raise RuntimeError("Image Studio template requires a 320 × 176 screen")
                captures.append(rows)
            for y, (base, black, white) in enumerate(zip(*captures)):
                opaque = bytearray()
                overlay = bytearray()
                for x in range(width):
                    i = x * 3
                    opaque += base[i:i + 3] + b"\xff"
                    dark = black[i:i + 3]
                    light = white[i:i + 3]
                    if dark == light:
                        overlay += dark + b"\xff"
                    elif dark == bytes(3) and light == b"\xff" * 3:
                        overlay += bytes(4)
                    else:
                        # CLEAR draws the base panel colour at 25% alpha. The browser
                        # blends at 8-bit precision while the LCD rounds to RGB565.
                        if y < 28 or style != "clear" or not all(180 <= b - a <= 200 for a, b in zip(dark, light)):
                            raise RuntimeError(f"Unexpected alpha in {mode}/{style} at {x},{y}")
                        overlay += base[i:i + 3] + b"\x40"
                template.append(bytes(opaque + overlay))
    target = ROOT / "tools" / "art_studio" / "lcd-template.png"
    write_png(target, 640, len(template), template, alpha=True)
    print(f"Image Studio template -> {target}")


PAGE = """<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Nexfoot Display</title>
<style>
:root{{--bg:#f4f4f2;--fg:#1b1b1b;--muted:#666;--card:#fff;--line:#ddd}}
@media (prefers-color-scheme:dark){{:root{{--bg:#151515;--fg:#eee;--muted:#999;--card:#202020;--line:#333}}}}
body{{margin:0;padding:16px;background:var(--bg);color:var(--fg);font:14px system-ui,sans-serif}}
h1{{font-size:18px;margin:0 0 4px}} p{{margin:0 0 16px;color:var(--muted)}}
.grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(min(100%,680px),1fr));gap:16px}}
figure{{margin:0;background:var(--card);border:1px solid var(--line);border-radius:8px;padding:12px}}
.bezel{{background:#111;border-radius:6px;padding:10px;display:inline-block;max-width:100%;box-sizing:border-box}}
img{{display:block;width:640px;max-width:100%;image-rendering:pixelated;aspect-ratio:320/176}}
figcaption{{margin-top:8px}} b{{font-family:ui-monospace,monospace}} span{{color:var(--muted)}}
</style></head><body>
<h1>Nexfoot display emulator</h1>
<p>Rendered {stamp} from md400_display.c · 320×176 shown at 2× · reloads every 2 s</p>
<div class="grid">{figures}</div>
<script>
let last="{stamp}";
setInterval(()=>fetch("stamp.txt?"+Date.now()).then(r=>r.text()).then(t=>{{if(t.trim()&&t.trim()!==last)location.reload()}}).catch(()=>{{}}),2000);
</script></body></html>"""


def render(names: list[str]) -> None:
    build()
    available = scenarios()
    chosen = [s for s in available if not names or s[0] in names]
    figures = []
    for name, description in chosen:
        bmp, png = OUT / f"{name}.bmp", OUT / f"{name}.png"
        subprocess.run([str(EXE), str(bmp), name], check=True)
        write_png(png, *bmp_pixels(bmp))
        bmp.unlink()
        figures.append(f'<figure><div class="bezel"><img src="{name}.png?{time.time():.0f}" alt="{name}"></div>'
                       f"<figcaption><b>{name}</b> <span>{description}</span></figcaption></figure>")
    stamp = time.strftime("%H:%M:%S")
    (OUT / "index.html").write_text(PAGE.format(stamp=stamp, figures="".join(figures)), encoding="utf-8")
    (OUT / "stamp.txt").write_text(stamp)
    print(f"{stamp} rendered {len(chosen)} screens -> {OUT / 'index.html'}")


def serve(port: int) -> None:
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(OUT))
    handler.log_message = lambda *args: None
    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(f"gallery: http://127.0.0.1:{port}/index.html")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("scenarios", nargs="*")
    parser.add_argument("--watch", action="store_true", help="re-render when a source file changes")
    parser.add_argument("--serve", type=int, metavar="PORT", help="serve the gallery on 127.0.0.1:PORT")
    parser.add_argument("--studio-template", action="store_true", help="regenerate the Image Studio LCD template")
    args = parser.parse_args()
    sys.stdout.reconfigure(line_buffering=True)
    if args.studio_template:
        render_studio_template()
        return
    render(args.scenarios)
    if args.serve:
        serve(args.serve)
    if not (args.watch or args.serve):
        return
    stamps = {p: p.stat().st_mtime for p in WATCH if p.exists()}
    while True:
        time.sleep(0.5)
        if not args.watch:
            continue
        now = {p: p.stat().st_mtime for p in WATCH if p.exists()}
        if now != stamps:
            stamps = now
            try:
                render(args.scenarios)
            except (RuntimeError, subprocess.CalledProcessError) as error:
                print(f"{time.strftime('%H:%M:%S')} {error}")


if __name__ == "__main__":
    main()
