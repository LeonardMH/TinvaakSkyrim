"""Copy a Tinvaak build into a mod folder (MO2) or a game Data folder.

Layout written under the destination:
  SKSE/Plugins/Tinvaak.dll (+ .pdb)
  SKSE/Plugins/Tinvaak/TinvaakListener.exe (+ .pdb, sherpa-onnx and onnxruntime DLLs)
  SKSE/Plugins/Tinvaak/models/<model id>/...  and models/silero_vad.onnx
  SKSE/Plugins/Tinvaak/lang/*.json
  SKSE/Plugins/Tinvaak/tests/*.json             (only with --dev)

Usage: python tools/deploy.py [--dest DIR] [--mode releasedbg] [--model ID] [--dev]
Defaults come from TINVAAK_DEPLOY_DIR and TINVAAK_MODEL.
"""

from __future__ import annotations

import argparse
import os
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LISTENER_DLLS = ["sherpa-onnx-c-api.dll", "onnxruntime.dll", "onnxruntime_providers_shared.dll"]


def copy_if_changed(src: Path, dst: Path) -> bool:
    if dst.exists():
        s, d = src.stat(), dst.stat()
        if s.st_size == d.st_size and int(s.st_mtime) <= int(d.st_mtime):
            return False
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)
    return True


def copy_tree(src: Path, dst: Path) -> int:
    n = 0
    for f in src.rglob("*"):
        if f.is_file():
            n += copy_if_changed(f, dst / f.relative_to(src))
    return n


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dest", default=os.environ.get("TINVAAK_DEPLOY_DIR"))
    ap.add_argument("--mode", default="releasedbg")
    ap.add_argument("--model", default=os.environ.get("TINVAAK_MODEL"))
    ap.add_argument("--dev", action="store_true", help="also deploy in-game test scripts")
    args = ap.parse_args()
    if not args.dest:
        sys.exit("No destination: set TINVAAK_DEPLOY_DIR (build.local.bat) or pass --dest")

    out = ROOT / "build" / "windows" / "x64" / args.mode
    dest = Path(args.dest)
    plugins = dest / "SKSE" / "Plugins"
    home = plugins / "Tinvaak"
    changed = 0

    for name in ["Tinvaak.dll", "Tinvaak.pdb"]:
        changed += copy_if_changed(out / name, plugins / name)
    for name in ["TinvaakListener.exe", "TinvaakListener.pdb", *LISTENER_DLLS]:
        changed += copy_if_changed(out / name, home / name)

    models = ROOT / "models"
    if (models / "silero_vad.onnx").exists():
        changed += copy_if_changed(models / "silero_vad.onnx", home / "models" / "silero_vad.onnx")
    if args.model:
        src = models / args.model
        if not src.is_dir():
            sys.exit(f"Model {args.model} not found under models/ (run tools/fetch_models.py)")
        changed += copy_tree(src, home / "models" / args.model)

    changed += copy_tree(ROOT / "res" / "lang", home / "lang")
    if args.dev:
        changed += copy_tree(ROOT / "tests" / "game", home / "tests")

    print(f"Deployed to {dest} ({changed} files changed)")


if __name__ == "__main__":
    main()
