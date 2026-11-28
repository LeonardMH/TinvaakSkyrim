"""Fetch pinned binary dependencies that are not available as xmake packages.

Every download is checked against a pinned SHA-256 before it is unpacked.
Usage: python tools/fetch_deps.py [--force]
"""

from __future__ import annotations

import argparse
import hashlib
import shutil
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

DEPS = [
    {
        "name": "sherpa-onnx",
        "version": "2.0.3",
        "url": "https://github.com/k2-fsa/sherpa-onnx/releases/download/v2.0.3/"
        "sherpa-onnx-v2.0.3-win-x64-shared-MD-Release-no-tts.tar.bz2",
        "sha256": "88adaac47d3b3fe5b341634fd17f8287340d1b99e23ba1b5a57ffc0a2a38d0bc",
        "dest": ROOT / "lib" / "sherpa-onnx",
        # keep headers, import libs and DLLs; drop the example executables
        "keep": lambda rel: not (rel.startswith("bin/") and rel.endswith(".exe")),
    },
]


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def download(url: str, out: Path) -> None:
    req = urllib.request.Request(url, headers={"User-Agent": "tinvaak-build"})
    with urllib.request.urlopen(req, timeout=120) as r, out.open("wb") as f:
        shutil.copyfileobj(r, f)


def fetch(dep: dict, force: bool) -> None:
    dest: Path = dep["dest"]
    stamp = dest / ".version"
    if not force and stamp.exists() and stamp.read_text().strip() == dep["sha256"]:
        print(f"{dep['name']} {dep['version']}: up to date")
        return
    with tempfile.TemporaryDirectory() as tmp:
        archive = Path(tmp) / "archive.tar.bz2"
        print(f"{dep['name']} {dep['version']}: downloading")
        download(dep["url"], archive)
        got = sha256_of(archive)
        if got != dep["sha256"]:
            sys.exit(f"{dep['name']}: SHA-256 mismatch (got {got}, want {dep['sha256']})")
        if dest.exists():
            shutil.rmtree(dest)
        dest.mkdir(parents=True)
        with tarfile.open(archive, "r:bz2") as tar:
            for member in tar.getmembers():
                parts = member.name.split("/", 1)
                if len(parts) < 2 or not parts[1]:
                    continue
                rel = parts[1]
                if not dep["keep"](rel):
                    continue
                member.name = rel
                tar.extract(member, dest, filter="data")
        stamp.write_text(dep["sha256"])
        print(f"{dep['name']} {dep['version']}: installed to {dest.relative_to(ROOT)}")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()
    for dep in DEPS:
        fetch(dep, args.force)


if __name__ == "__main__":
    main()
