"""List named records from a Skyrim SE plugin (read only).

Used to build realistic recognition test vocabularies and the in-game fixture from real
spell packs. Prints JSON: [{"type": "SPEL", "plugin": ..., "id": "0x...", "editorId": ..., "name": ...,
"spellType": ..., "castType": ..., "delivery": ..., "cost": ...}].

Usage: python tools/esp_names.py PLUGIN.esp [--types SPEL,SHOU,WEAP,...]
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
import zlib
from pathlib import Path

SPELL_TYPES = {0: "spell", 1: "disease", 2: "power", 3: "lesserPower", 4: "ability", 5: "poison",
               6: "addition", 7: "voice"}
CAST_TYPES = {0: "constant", 1: "fireAndForget", 2: "concentration", 3: "scroll"}
DELIVERY = {0: "self", 1: "touch", 2: "aimed", 3: "targetActor", 4: "targetLocation"}


def subrecords(data: bytes):
    pos = 0
    big = None
    while pos + 6 <= len(data):
        sig = data[pos:pos + 4].decode("latin-1")
        size = struct.unpack_from("<H", data, pos + 4)[0]
        pos += 6
        if sig == "XXXX":
            big = struct.unpack_from("<I", data, pos)[0]
            pos += size
            continue
        if big is not None:
            size, big = big, None
        yield sig, data[pos:pos + size]
        pos += size


def cstring(b: bytes) -> str:
    return b.split(b"\0", 1)[0].decode("cp1252", errors="replace")


def walk(buf: bytes, start: int, end: int, wanted: set[str], out: list, masters: list[str], plugin: str,
         localized: bool):
    pos = start
    while pos + 24 <= end:
        sig = buf[pos:pos + 4].decode("latin-1")
        size = struct.unpack_from("<I", buf, pos + 4)[0]
        if sig == "GRUP":
            walk(buf, pos + 24, pos + size, wanted, out, masters, plugin, localized)
            pos += size
            continue
        flags, form_id = struct.unpack_from("<II", buf, pos + 8)
        body = buf[pos + 24:pos + 24 + size]
        pos += 24 + size
        if sig not in wanted:
            continue
        if flags & 0x00040000:
            body = zlib.decompress(body[4:])
        rec = {"type": sig}
        master_index = form_id >> 24
        owner = masters[master_index] if master_index < len(masters) else plugin
        rec["plugin"] = owner
        rec["id"] = f"0x{form_id & 0xFFFFFF:06X}"
        for s, d in subrecords(body):
            if s == "EDID":
                rec["editorId"] = cstring(d)
            elif s == "FULL":
                rec["name"] = f"<lstring {struct.unpack_from('<I', d)[0]}>" if localized else cstring(d)
            elif s == "SPIT" and sig == "SPEL" and len(d) >= 28:
                cost, sflags, stype, charge, cast, delivery = struct.unpack_from("<IIIfII", d)
                rec.update(cost=cost, spellType=SPELL_TYPES.get(stype, stype), chargeTime=round(charge, 2),
                           castType=CAST_TYPES.get(cast, cast), delivery=DELIVERY.get(delivery, delivery))
        if "name" in rec:
            out.append(rec)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("plugin")
    ap.add_argument("--types", default="SPEL")
    args = ap.parse_args()
    path = Path(args.plugin)
    buf = path.read_bytes()
    if buf[:4] != b"TES4":
        sys.exit("not a TES4 plugin")
    size = struct.unpack_from("<I", buf, 4)[0]
    flags = struct.unpack_from("<I", buf, 8)[0]
    masters = [cstring(d) for s, d in subrecords(buf[24:24 + size]) if s == "MAST"]
    out: list = []
    walk(buf, 24 + size, len(buf), set(args.types.split(",")), out, masters, path.name, bool(flags & 0x80))
    json.dump(out, sys.stdout, indent=1)


if __name__ == "__main__":
    main()
