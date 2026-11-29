"""Build a release archive laid out for MO2 / Vortex (archive root = Data).

dist/Tinvaak-<version>.zip:
  SKSE/Plugins/Tinvaak.dll (+ .pdb unless --no-pdb)
  SKSE/Plugins/Tinvaak/TinvaakListener.exe, sherpa-onnx and onnxruntime DLLs
  SKSE/Plugins/Tinvaak/models/silero_vad.onnx, models/<model id>/...
  SKSE/Plugins/Tinvaak/lang/en.json
  SKSE/Plugins/Tinvaak/licenses/...   (Tinvaak MIT, CommonLibSSE-NG GPL-3.0 + exceptions, SKSE Menu
                                       Framework LGPL-2.1, sherpa-onnx Apache-2.0, model licenses)

Usage: python tools/package.py [--mode releasedbg] [--model ID] [--no-pdb]
"""

from __future__ import annotations

import argparse
import re
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LISTENER_DLLS = ["sherpa-onnx-c-api.dll", "onnxruntime.dll", "onnxruntime_providers_shared.dll"]


def version() -> str:
    m = re.search(r'set_version\("([^"]+)"\)', (ROOT / "xmake.lua").read_text(encoding="utf-8"))
    return m.group(1) if m else "0.0.0"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", default="releasedbg")
    ap.add_argument("--model", default="sherpa-onnx-zipformer-small-en-2023-06-26")
    ap.add_argument("--no-pdb", action="store_true")
    args = ap.parse_args()

    out = ROOT / "build" / "windows" / "x64" / args.mode
    model_dir = ROOT / "models" / args.model
    for need in [out / "Tinvaak.dll", out / "TinvaakListener.exe", ROOT / "models" / "silero_vad.onnx", model_dir / "model.json"]:
        if not need.exists():
            sys.exit(f"missing {need} (build, then run tools/fetch_models.py)")

    files: list[tuple[Path, str]] = [(out / "Tinvaak.dll", "SKSE/Plugins/Tinvaak.dll")]
    if not args.no_pdb:
        files.append((out / "Tinvaak.pdb", "SKSE/Plugins/Tinvaak.pdb"))
    home = "SKSE/Plugins/Tinvaak"
    files.append((out / "TinvaakListener.exe", f"{home}/TinvaakListener.exe"))
    for dll in LISTENER_DLLS:
        files.append((out / dll, f"{home}/{dll}"))
    files.append((ROOT / "models" / "silero_vad.onnx", f"{home}/models/silero_vad.onnx"))
    for f in sorted(model_dir.iterdir()):
        if f.is_file() and f.name not in (".sha256", "bpe.model", "README.md"):
            files.append((f, f"{home}/models/{args.model}/{f.name}"))
    for f in sorted((ROOT / "res" / "lang").glob("*.json")):
        files.append((f, f"{home}/lang/{f.name}"))
    lic = f"{home}/licenses"
    files += [
        (ROOT / "LICENSE", f"{lic}/Tinvaak-MIT.txt"),
        (ROOT / "THIRD_PARTY.md", f"{lic}/THIRD_PARTY.md"),
        (ROOT / "lib" / "commonlibsse-ng" / "COPYING.txt", f"{lic}/CommonLibSSE-NG-GPL-3.0.txt"),
        (ROOT / "lib" / "commonlibsse-ng" / "EXCEPTIONS.md", f"{lic}/CommonLibSSE-NG-EXCEPTIONS.md"),
        (ROOT / "lib" / "SKSEMenuFramework" / "LICENSE", f"{lic}/SKSE-Menu-Framework-LGPL-2.1.txt"),
    ]
    if (model_dir / "LICENSE").exists():
        files.append((model_dir / "LICENSE", f"{lic}/model-{args.model}.txt"))

    dist = ROOT / "dist"
    dist.mkdir(exist_ok=True)
    archive = dist / f"Tinvaak-{version()}.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for src, dest in files:
            if not src.exists():
                sys.exit(f"missing {src}")
            z.write(src, dest)
    size = archive.stat().st_size / (1024 * 1024)
    print(f"{archive} ({size:.1f} MB, {len(files)} files)")


if __name__ == "__main__":
    main()
