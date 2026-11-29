"""Fetch speech models for the listener, each checked against a pinned SHA-256.

Writes models/<model id>/ with the model files and a model.json the listener reads,
plus models/silero_vad.onnx. The models/ folder is git-ignored.

Usage: python tools/fetch_models.py [--all | MODEL_ID ...] [--list]
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import sys
import tarfile
import tempfile
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MODELS = ROOT / "models"
ASR = "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/"

VAD = {
    "url": ASR + "silero_vad.onnx",
    "sha256": "9e2449e1087496d8d4caba907f23e0bd3f78d91fa552479bb9c23ac09cbb1fd6",
    "license": "MIT (Silero VAD)",
}

CATALOG = {
    "sherpa-onnx-zipformer-small-en-2023-06-26": {
        "archive": ASR + "sherpa-onnx-zipformer-small-en-2023-06-26.tar.bz2",
        "sha256": "c8bff1091c26c49731cddbcd60ef18061142ea11523df1b73bf1b14451b9c15e",
        "files": ["encoder-epoch-99-avg-1.int8.onnx", "decoder-epoch-99-avg-1.onnx",
                  "joiner-epoch-99-avg-1.int8.onnx", "tokens.txt", "README.md"],
        # The archive has no bpe.vocab, which plain-text hotwords need. The training repo's
        # SentencePiece model is fetched at a pinned revision and converted below.
        "extra": [{
            "url": "https://huggingface.co/Zengwei/icefall-asr-librispeech-zipformer-small-2023-05-16/"
                   "resolve/295a92fd180ac505a1bbbbed102c791a2525341a/data/lang_bpe_500/bpe.model",
            "sha256": "c53433de083c4a6ad12d034550ef22de68cec62c4f58932a7b6b8b2f1e743fa5",
            "name": "bpe.model",
        }],
        "config": {
            "engine": "transducer",
            "encoder": "encoder-epoch-99-avg-1.int8.onnx",
            "decoder": "decoder-epoch-99-avg-1.onnx",
            "joiner": "joiner-epoch-99-avg-1.int8.onnx",
            "tokens": "tokens.txt",
            "modelingUnit": "bpe",
            "bpeVocab": "bpe.vocab",
            "hotwordsCase": "upper",
            "license": "Apache-2.0 (icefall / k2-fsa)",
        },
    },
    "sherpa-onnx-moonshine-tiny-en-quantized-2026-02-27": {
        "archive": ASR + "sherpa-onnx-moonshine-tiny-en-quantized-2026-02-27.tar.bz2",
        "sha256": "9ec31b342d8fa3240c3b81b8f82e1cf7e3ac467c93ca5a999b741d5887164f8d",
        "files": ["encoder_model.ort", "decoder_model_merged.ort", "tokens.txt", "LICENSE"],
        "config": {
            "engine": "moonshine",
            "encoder": "encoder_model.ort",
            "mergedDecoder": "decoder_model_merged.ort",
            "tokens": "tokens.txt",
            "license": "MIT (Moonshine, Useful Sensors)",
        },
    },
    "sherpa-onnx-moonshine-base-en-quantized-2026-02-27": {
        "archive": ASR + "sherpa-onnx-moonshine-base-en-quantized-2026-02-27.tar.bz2",
        "sha256": "43232c1d13013d37317163baec3135bd771a186a4356f28c889bab453bb0e891",
        "files": ["encoder_model.ort", "decoder_model_merged.ort", "tokens.txt", "LICENSE"],
        "config": {
            "engine": "moonshine",
            "encoder": "encoder_model.ort",
            "mergedDecoder": "decoder_model_merged.ort",
            "tokens": "tokens.txt",
            "license": "MIT (Moonshine, Useful Sensors)",
        },
    },
}

DEFAULT = "sherpa-onnx-zipformer-small-en-2023-06-26"


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def download(url: str, out: Path, want: str) -> None:
    req = urllib.request.Request(url, headers={"User-Agent": "tinvaak-build"})
    with urllib.request.urlopen(req, timeout=300) as r, out.open("wb") as f:
        shutil.copyfileobj(r, f)
    got = sha256_of(out)
    if got != want:
        out.unlink(missing_ok=True)
        sys.exit(f"SHA-256 mismatch for {url}\n  got  {got}\n  want {want}")


def read_varint(buf: bytes, pos: int) -> tuple[int, int]:
    value, shift = 0, 0
    while True:
        b = buf[pos]
        pos += 1
        value |= (b & 0x7F) << shift
        if b < 0x80:
            return value, pos
        shift += 7


def sentencepiece_vocab(model: bytes) -> list[tuple[str, float]]:
    """Reads the pieces and scores from a SentencePiece ModelProto (field 1, repeated)."""
    pieces = []
    pos = 0
    while pos < len(model):
        key, pos = read_varint(model, pos)
        field, wire = key >> 3, key & 7
        if wire == 2:
            length, pos = read_varint(model, pos)
            body = model[pos:pos + length]
            pos += length
            if field != 1:
                continue
            piece, score, p = "", 0.0, 0
            while p < len(body):
                k, p = read_varint(body, p)
                f, w = k >> 3, k & 7
                if w == 2:
                    n, p = read_varint(body, p)
                    if f == 1:
                        piece = body[p:p + n].decode("utf-8")
                    p += n
                elif w == 5:
                    if f == 2:
                        score = struct.unpack("<f", body[p:p + 4])[0]
                    p += 4
                elif w == 0:
                    _, p = read_varint(body, p)
                elif w == 1:
                    p += 8
                else:
                    raise ValueError("unexpected wire type in SentencePiece")
            pieces.append((piece, score))
        elif wire == 0:
            _, pos = read_varint(model, pos)
        elif wire == 5:
            pos += 4
        elif wire == 1:
            pos += 8
        else:
            raise ValueError("unexpected wire type in ModelProto")
    return pieces


def fetch_vad(force: bool) -> None:
    dest = MODELS / "silero_vad.onnx"
    if dest.exists() and not force and sha256_of(dest) == VAD["sha256"]:
        print("silero_vad.onnx: up to date")
        return
    MODELS.mkdir(parents=True, exist_ok=True)
    print("silero_vad.onnx: downloading")
    download(VAD["url"], dest, VAD["sha256"])


def fetch_model(model_id: str, force: bool) -> None:
    spec = CATALOG[model_id]
    dest = MODELS / model_id
    stamp = dest / ".sha256"
    if stamp.exists() and not force and stamp.read_text().strip() == spec["sha256"]:
        print(f"{model_id}: up to date")
        return
    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = Path(tmp)
        archive = tmpdir / "model.tar.bz2"
        print(f"{model_id}: downloading")
        download(spec["archive"], archive, spec["sha256"])
        if dest.exists():
            shutil.rmtree(dest)
        dest.mkdir(parents=True)
        wanted = set(spec["files"])
        with tarfile.open(archive, "r:bz2") as tar:
            for member in tar.getmembers():
                name = member.name.split("/", 1)[-1]
                if name in wanted and member.isfile():
                    member.name = name
                    tar.extract(member, dest, filter="data")
        missing = [f for f in wanted if not (dest / f).exists()]
        if missing:
            sys.exit(f"{model_id}: archive is missing {missing}")
        for extra in spec.get("extra", []):
            out = dest / extra["name"]
            download(extra["url"], out, extra["sha256"])
        if (dest / "bpe.model").exists():
            vocab = sentencepiece_vocab((dest / "bpe.model").read_bytes())
            with (dest / "bpe.vocab").open("w", encoding="utf-8", newline="\n") as f:
                for piece, score in vocab:
                    f.write(f"{piece}\t{score:g}\n")
    config = dict(spec["config"])
    config["id"] = model_id
    (dest / "model.json").write_text(json.dumps(config, indent=2) + "\n", encoding="utf-8")
    stamp.write_text(spec["sha256"])
    print(f"{model_id}: installed")


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("models", nargs="*", help=f"model ids (default: {DEFAULT})")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()
    if args.list:
        for k, v in CATALOG.items():
            print(f"{k}  [{v['config']['engine']}]  {v['config']['license']}")
        return
    ids = list(CATALOG) if args.all else (args.models or [DEFAULT])
    for m in ids:
        if m not in CATALOG:
            sys.exit(f"unknown model {m}; known: {', '.join(CATALOG)}")
    fetch_vad(args.force)
    for m in ids:
        fetch_model(m, args.force)


if __name__ == "__main__":
    main()
