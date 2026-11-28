"""Launch the game through Tinvaak Dev many times and count startup crashes (spike S8).

Each launch waits for Engine Fixes' "time to main menu" log line (written at data-loaded time),
keeps the game alive a few more seconds, then ends it. A launch that exits before that counts as a
startup crash; the Windows "Application Error" event gives the faulting module and offset.

Options change the setup for the whole run and are put back afterwards:
  --no-tinvaak   hide Tinvaak.dll in mods/Tinvaak (dev), to see whether a crash is ours
  --vsync N      set iVSyncPresentInterval in the Tinvaak Dev profile's skyrimprefs.ini
  --no-parallax-fix
                 turn off Engine Fixes' BSLightingShader parallax fix, as run_game_tests.py does
                 (an EngineFixesCustom.toml in mods/Tinvaak (dev)); Engine Fixes writes that patch
                 into live render code at data-loaded time

Usage: python tools/launch_stress.py --count 20 [--no-tinvaak] [--vsync 1] [--no-parallax-fix] [--alive 10]

Like run_game_tests.py, run it from a normal PowerShell or cmd window. It protects the same
state: MO2's selected profile, the shared overwrite folder and Tinvaak's user files.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime

import run_game_tests as rg

ENGINE_FIXES_LOG = rg.SKSE_DIR / "EngineFixes.log"
PREFS = rg.INSTANCE / "profiles" / rg.PROFILE / "skyrimprefs.ini"
DLL = rg.DEV_MOD / "SKSE" / "Plugins" / "Tinvaak.dll"


def engine_fixes_log(since: float) -> str:
    try:
        if ENGINE_FIXES_LOG.stat().st_mtime < since:
            return ""
        return ENGINE_FIXES_LOG.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def reached_main_menu(since: float) -> bool:
    return "time to main menu" in engine_fixes_log(since)


def crash_events(since: datetime) -> list[str]:
    """Faulting module and offset of SkyrimSE.exe crashes logged since `since`."""
    ps = (
        "Get-WinEvent -FilterHashtable @{LogName='Application'; ProviderName='Application Error'; "
        f"StartTime=[datetime]'{since.strftime('%Y-%m-%dT%H:%M:%S')}'}} -ErrorAction SilentlyContinue | "
        "Where-Object { $_.Message -match 'SkyrimSE.exe' } | ForEach-Object { $_.Message }"
    )
    r = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True)
    out = []
    for msg in r.stdout.split("Faulting application name:")[1:]:
        mod = re.search(r"Faulting module name: ([^,\r\n]+)", msg)
        off = re.search(r"Fault offset: (0x[0-9a-fA-F]+)", msg)
        code = re.search(r"Exception code: (0x[0-9a-fA-F]+)", msg)
        out.append(f"{mod.group(1) if mod else '?'}+{off.group(1) if off else '?'} ({code.group(1) if code else '?'})")
    return out


def set_vsync(value: str | None) -> str | None:
    """Sets iVSyncPresentInterval and returns the file's previous text (None if unchanged)."""
    if value is None:
        return None
    text = PREFS.read_text(encoding="utf-8", errors="replace")
    new, n = re.subn(r"(?m)^iVSyncPresentInterval\s*=.*$", f"iVSyncPresentInterval={value}", text)
    if n == 0:
        new = re.sub(r"(?m)^\[Display\]\s*$", f"[Display]\niVSyncPresentInterval={value}", text, count=1)
    PREFS.write_text(new, encoding="utf-8")
    return text


def launch_once(alive: float, timeout: float) -> dict:
    started = time.time()
    started_dt = datetime.now()
    mo2 = subprocess.Popen([str(rg.INSTANCE / "ModOrganizer.exe"), "-p", rg.PROFILE, f"moshortcut://:{rg.EXECUTABLE}"],
                           cwd=str(rg.INSTANCE))
    result = {"start": started_dt.isoformat(timespec="seconds"), "outcome": "timeout"}
    game_pid = None
    menu_at = None
    while time.time() - started < timeout:
        time.sleep(0.5)
        if game_pid is None:
            pids = rg.running("SkyrimSE.exe")
            if pids:
                game_pid = pids[0]
                result["gameStartSec"] = round(time.time() - started, 1)
            elif rg.spawn_failed(started - 1):
                result["outcome"] = "spawn failed"
                subprocess.run(["taskkill", "/PID", str(mo2.pid), "/F"], capture_output=True)
                break
            continue
        if not rg.running("SkyrimSE.exe"):
            result["outcome"] = "crash after main menu" if menu_at else "crash before main menu"
            break
        if menu_at is None and reached_main_menu(started):
            menu_at = time.time()
            result["mainMenuSec"] = round(menu_at - started, 1)
            result["parallaxPatched"] = "parallax bug fix" in engine_fixes_log(started)
        if menu_at and time.time() - menu_at >= alive:
            result["outcome"] = "ok"
            break
    if game_pid and rg.running("SkyrimSE.exe"):
        subprocess.run(["taskkill", "/PID", str(game_pid), "/F"], capture_output=True)
    for _ in range(60):
        if mo2.poll() is not None and not rg.running("ModOrganizer.exe"):
            break
        time.sleep(1)
    else:
        result["note"] = "MO2 still running"
    if result["outcome"].startswith("crash"):
        time.sleep(3)  # Windows writes the Application Error event a moment after the exit
        result["events"] = crash_events(started_dt)
    return result


def main() -> int:
    sys.stdout.reconfigure(line_buffering=True)
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=20)
    ap.add_argument("--alive", type=float, default=10.0, help="seconds to keep the game running after data load")
    ap.add_argument("--timeout", type=float, default=120.0, help="per launch")
    ap.add_argument("--no-tinvaak", action="store_true")
    ap.add_argument("--vsync", default=None)
    ap.add_argument("--no-parallax-fix", action="store_true")
    ap.add_argument("--label", default="")
    args = ap.parse_args()

    for image in ("ModOrganizer.exe", "SkyrimSE.exe", "skse64_loader.exe"):
        if rg.running(image):
            print(f"{image} is running; close it first")
            return 2
    if rg.job_forbids_breakaway():
        print("this shell's job object forbids breakaway; run from a normal PowerShell or cmd window")
        return 2

    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    run_dir = rg.OUT / "launch-stress" / f"{stamp}{'-' + args.label if args.label else ''}"
    run_dir.mkdir(parents=True, exist_ok=True)
    ini = rg.INSTANCE / "ModOrganizer.ini"
    selected = rg.read_selected_profile(ini)
    overwrite = rg.INSTANCE / "overwrite"
    manifest = rg.snapshot_dir(overwrite, run_dir / "overwrite-backup")
    user_backup = run_dir / "user-backup"
    user_backup.mkdir()
    rg.USER_DIR.mkdir(parents=True, exist_ok=True)
    kept = []
    for name in ("settings.json", "aliases.json", "library.json"):
        for suffix in ("", ".bak"):
            f = rg.USER_DIR / (name + suffix)
            if f.exists():
                shutil.copy2(f, user_backup / f.name)
                kept.append(f.name)
    (rg.USER_DIR / "testrun.json").unlink(missing_ok=True)

    hidden = None
    prefs_text = None
    results = []
    setup = {"tinvaak": not args.no_tinvaak, "vsync": args.vsync, "parallaxFix": not args.no_parallax_fix,
             "alive": args.alive}
    print(f"{args.count} launches; setup {setup}")
    wrote_custom = False
    try:
        if args.no_tinvaak and DLL.exists():
            hidden = DLL.with_suffix(".dll.off")
            DLL.rename(hidden)
        if args.no_parallax_fix:
            wrote_custom = rg.engine_fixes_override_on()
        prefs_text = set_vsync(args.vsync)
        for i in range(1, args.count + 1):
            r = launch_once(args.alive, args.timeout)
            results.append(r)
            ev = "; ".join(r.get("events", []))
            patched = {True: ", parallax patched", False: ", parallax not patched"}.get(r.get("parallaxPatched"), "")
            print(f"#{i:2} {r['outcome']:22} game {r.get('gameStartSec', '-')} s, data loaded {r.get('mainMenuSec', '-')} s"
                  f"{patched}{'  ' + ev if ev else ''}{'  ' + r['note'] if 'note' in r else ''}")
            (run_dir / "results.json").write_text(json.dumps({"setup": setup, "launches": results}, indent=2), encoding="utf-8")
            if r["outcome"] in ("spawn failed", "timeout") or r.get("note"):
                print("stopping: the launch loop itself failed")
                break
    finally:
        if hidden and hidden.exists():
            hidden.rename(DLL)
        if wrote_custom:
            rg.EF_CUSTOM.unlink(missing_ok=True)
        if prefs_text is not None:
            PREFS.write_text(prefs_text, encoding="utf-8")
        for n in rg.restore_overwrite(overwrite, run_dir / "overwrite-backup", manifest, run_dir / "overwrite-captures"):
            print("  " + n)
        rg.restore_selected_profile(ini, selected)
        for name in kept:
            shutil.copy2(user_backup / name, rg.USER_DIR / name)
        for name in ("settings.json", "aliases.json", "library.json"):
            if name not in kept and (rg.USER_DIR / name).exists():
                (rg.USER_DIR / name).unlink()

    crashes = [r for r in results if r["outcome"].startswith("crash")]
    print(f"\n{len(crashes)} of {len(results)} launches crashed; setup {setup}")
    print(f"results: {run_dir / 'results.json'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
