"""Run the automated in-game suite through the Tinvaak Dev MO2 profile (spike S8).

1. Refuses to start while MO2 or Skyrim is running.
2. Deploys the build to mods/Tinvaak (dev) with the test scripts.
3. Saves what it must put back: MO2's selected profile, the shared overwrite folder, and
   Tinvaak's own settings, aliases, library and vocabulary files.
4. Writes testrun.json (which turns on the plugin's test mode) and launches the game through
   MO2's "LoreRim" (SKSE) executable with the Tinvaak Dev profile.
5. Waits for TinvaakTestReport.json; the plugin quits the game when done. After a timeout it
   kills only the SkyrimSE.exe it started. MO2 is only ended when it failed to start the game
   (it then waits forever behind a lock window). A crash before the main menu (Engine Fixes'
   startup race, spike S8) is added to out/startup-log.jsonl and the game is launched once more.
6. Restores everything from step 3, removes testrun.json, prints the report.

Usage: python tools/run_game_tests.py [--suite smoke,spells,...|all] [--timeout 900] [--no-parallax-fix]

Each run starts a new game in the fixture cell and grants the kit in tests/game/fixture.json;
the scripts share that session and test mode resets state between them.
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
import re
import shutil
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INSTANCE = Path(os.environ.get("TINVAAK_MO2", r"C:\Modlists\LoreRim"))
PROFILE = "Tinvaak Dev"
EXECUTABLE = "LoreRim"
DEV_MOD = INSTANCE / "mods" / "Tinvaak (dev)"
SKSE_DIR = Path(os.environ["USERPROFILE"]) / "Documents" / "My Games" / "Skyrim Special Edition" / "SKSE"
USER_DIR = SKSE_DIR / "Tinvaak"
REPORT = SKSE_DIR / "TinvaakTestReport.json"
OUT = ROOT / "out"

# Engine Fixes writes its BSLightingShader parallax patch into live render code at data-loaded
# time, while the main menu is rendering. Now and then the game then crashed in
# BSLightingShader::SetupGeometry (SkyrimSE.exe+0x14ddb9d on 1.6.1170), with or without Tinvaak
# (spike S8). It was about 1 launch in 17 with the main menu uncapped; the Dev profile now has
# vsync on, as Ultra does through Display Tweaks. Runs keep the fix, log every launch's startup to
# STARTUP_LOG so the rate can be watched, and launch once more after a startup crash.
# --no-parallax-fix turns the fix off through Engine Fixes' own override file, written into the dev
# mod folder for the run only.
EF_CUSTOM = DEV_MOD / "SKSE" / "Plugins" / "EngineFixesCustom.toml"
EF_CUSTOM_TEXT = "# Written by Tinvaak's test tools for one run (spike S8); removed afterwards.\n" \
                 "[Fixes]\nbBSLightingShaderParallaxBug = false\n"
ENGINE_FIXES_LOG = SKSE_DIR / "EngineFixes.log"
PREFS = INSTANCE / "profiles" / PROFILE / "skyrimprefs.ini"
STARTUP_LOG = OUT / "startup-log.jsonl"
STARTUP_CRASH = "crash before main menu"


def engine_fixes_override_on() -> bool:
    """Writes the override and returns True, or returns False if one is already there."""
    if EF_CUSTOM.exists():
        return False
    EF_CUSTOM.parent.mkdir(parents=True, exist_ok=True)
    EF_CUSTOM.write_text(EF_CUSTOM_TEXT, encoding="utf-8")
    return True


def engine_fixes_log(since: float) -> str:
    """Engine Fixes' log, if it was written since `since` (it rewrites it at each launch)."""
    try:
        if ENGINE_FIXES_LOG.stat().st_mtime < since:
            return ""
        return ENGINE_FIXES_LOG.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def reached_main_menu(since: float) -> bool:
    """Engine Fixes logs this line on the data-loaded message, after its late patches."""
    return "time to main menu" in engine_fixes_log(since)


def crash_events(since: datetime) -> list[str]:
    """Faulting module and offset of SkyrimSE.exe crashes in the Windows event log since `since`."""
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


def dev_vsync() -> str | None:
    """iVSyncPresentInterval in the Tinvaak Dev profile's skyrimprefs.ini."""
    try:
        m = re.search(r"(?m)^iVSyncPresentInterval\s*=\s*(\S+)", PREFS.read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return None
    return m.group(1) if m else None


def log_startup(tool: str, started: datetime, outcome: str, events: list[str], tinvaak: bool = True) -> None:
    """Appends one launch to STARTUP_LOG (git-ignored, kept across runs)."""
    record = {"time": started.isoformat(timespec="seconds"), "tool": tool, "outcome": outcome,
              "vsync": dev_vsync(), "parallaxFix": not EF_CUSTOM.exists(), "tinvaak": tinvaak, "events": events}
    STARTUP_LOG.parent.mkdir(parents=True, exist_ok=True)
    with STARTUP_LOG.open("a", encoding="utf-8") as f:
        f.write(json.dumps(record) + "\n")


def startup_summary() -> list[str]:
    """Launches and startup crashes in STARTUP_LOG, one line per setup."""
    if not STARTUP_LOG.exists():
        return []
    counts: dict[tuple, list[int]] = {}
    for line in STARTUP_LOG.read_text(encoding="utf-8").splitlines():
        try:
            r = json.loads(line)
        except json.JSONDecodeError:
            continue
        if r.get("outcome") not in ("main menu", STARTUP_CRASH):
            continue  # the launch itself failed; says nothing about the race
        key = (r.get("vsync"), r.get("parallaxFix"), r.get("tinvaak", True))
        n = counts.setdefault(key, [0, 0])
        n[0] += 1
        n[1] += r["outcome"] == STARTUP_CRASH
    return [f"vsync {v}, parallax fix {'on' if pf else 'off'}{'' if t else ', no Tinvaak'}: "
            f"{c} of {n} launches crashed before the main menu"
            for (v, pf, t), (n, c) in sorted(counts.items(), key=lambda kv: str(kv[0]))]


def job_forbids_breakaway() -> bool:
    """MO2 starts games with CREATE_BREAKAWAY_FROM_JOB. Inside a job object that does not allow
    breakaway (some terminals and agent shells run commands in one) that fails with
    ERROR_ACCESS_DENIED, and MO2 then waits forever behind its lock window."""
    if sys.platform != "win32":
        return False
    import ctypes
    from ctypes import wintypes

    class Basic(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("LimitFlags", wintypes.DWORD),
                    ("c", ctypes.c_size_t), ("d", ctypes.c_size_t), ("e", wintypes.DWORD),
                    ("f", ctypes.c_size_t), ("g", wintypes.DWORD), ("h", wintypes.DWORD)]

    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.GetCurrentProcess.restype = wintypes.HANDLE
    k32.IsProcessInJob.argtypes = [wintypes.HANDLE, wintypes.HANDLE, ctypes.POINTER(wintypes.BOOL)]
    k32.QueryInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD,
                                              ctypes.c_void_p]
    in_job = wintypes.BOOL()
    if not k32.IsProcessInJob(k32.GetCurrentProcess(), None, ctypes.byref(in_job)) or not in_job:
        return False
    info = Basic()
    if not k32.QueryInformationJobObject(None, 2, ctypes.byref(info), ctypes.sizeof(info), None):
        return False
    JOB_OBJECT_LIMIT_BREAKAWAY_OK = 0x800
    return not (info.LimitFlags & JOB_OBJECT_LIMIT_BREAKAWAY_OK)


def spawn_failed(since: float) -> bool:
    """usvfs logs "failed to spawn" when MO2 could not start the game's executable."""
    for log in (INSTANCE / "logs").glob("usvfs-*.log"):
        try:
            if log.stat().st_mtime >= since and "failed to spawn" in log.read_text(encoding="utf-8", errors="replace"):
                return True
        except OSError:
            pass
    return False


def running(image: str) -> list[int]:
    r = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {image}", "/FO", "CSV", "/NH"], capture_output=True, text=True)
    pids = []
    for row in csv.reader(io.StringIO(r.stdout)):
        if len(row) >= 2 and row[0].lower() == image.lower():
            pids.append(int(row[1]))
    return pids


def read_selected_profile(ini: Path) -> str | None:
    for line in ini.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("selected_profile="):
            return line
    return None


def restore_selected_profile(ini: Path, line: str | None) -> None:
    if line is None:
        return
    text = ini.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()
    changed = False
    for i, l in enumerate(lines):
        if l.startswith("selected_profile=") and l != line:
            lines[i] = line
            changed = True
    if changed:
        ini.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")
        print(f"restored MO2 {line}")


def snapshot_dir(src: Path, dst: Path) -> dict[str, tuple[int, int]]:
    manifest = {}
    if dst.exists():
        shutil.rmtree(dst)
    for f in src.rglob("*"):
        if f.is_file():
            rel = f.relative_to(src).as_posix()
            st = f.stat()
            manifest[rel] = (st.st_size, st.st_mtime_ns)
            out = dst / rel
            out.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, out)
    return manifest


def restore_overwrite(src: Path, backup: Path, manifest: dict[str, tuple[int, int]], captures: Path) -> list[str]:
    notes = []
    now = {f.relative_to(src).as_posix(): f for f in src.rglob("*") if f.is_file()}
    for rel, f in now.items():
        st = f.stat()
        if rel not in manifest:
            dest = captures / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.move(str(f), dest)
            notes.append(f"moved new file out of overwrite: {rel}")
        elif (st.st_size, st.st_mtime_ns) != manifest[rel]:
            shutil.copy2(backup / rel, f)
            notes.append(f"restored changed file: {rel}")
    for rel in manifest:
        if rel not in now:
            dest = src / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(backup / rel, dest)
            notes.append(f"restored deleted file: {rel}")
    # Remove now-empty folders that did not exist before.
    for d in sorted((p for p in src.rglob("*") if p.is_dir()), key=lambda p: len(p.parts), reverse=True):
        rel = d.relative_to(src).as_posix()
        if not any(d.iterdir()) and not any(k.startswith(rel + "/") for k in manifest):
            d.rmdir()
    return notes


def launch_once(timeout: float, n_scripts: int) -> tuple[str, dict | None]:
    """Launches the game through MO2 once and waits for it to finish.

    Returns how the startup went ("main menu", STARTUP_CRASH, "hung before main menu" or
    "no game") and the last test report read.
    """
    started = time.time()
    mo2 = subprocess.Popen([str(INSTANCE / "ModOrganizer.exe"), "-p", PROFILE, f"moshortcut://:{EXECUTABLE}"], cwd=str(INSTANCE))
    game_pid = None
    report = None
    last_report_mtime = 0.0
    menu = False
    exited = False
    while time.time() - started < timeout:
        time.sleep(2)
        if game_pid is None:
            pids = running("SkyrimSE.exe")
            if pids:
                game_pid = pids[0]
                print(f"game started (pid {game_pid}) after {time.time() - started:.0f} s")
            elif spawn_failed(started - 1):
                print("MO2 could not start skse64_loader.exe (see logs/mo_interface.log); ending MO2")
                subprocess.run(["taskkill", "/PID", str(mo2.pid), "/F"], capture_output=True)
                break
            elif mo2.poll() is not None and not running("ModOrganizer.exe") and time.time() - started > 20:
                print("MO2 exited and no game is running: the game failed to start or closed at once")
                break
        else:
            menu = menu or reached_main_menu(started)
            if not running("SkyrimSE.exe"):
                exited = True
                print(f"game exited after {time.time() - started:.0f} s")
                break
        if REPORT.exists() and REPORT.stat().st_mtime > last_report_mtime:
            last_report_mtime = REPORT.stat().st_mtime
            try:
                report = json.loads(REPORT.read_text(encoding="utf-8"))
                done = len(report.get("scripts", []))
                print(f"  report: {done}/{n_scripts} scripts, {report.get('passed')} passed, {report.get('failed')} failed")
            except json.JSONDecodeError:
                pass
    else:
        print(f"timed out after {timeout} s")
    if game_pid and running("SkyrimSE.exe"):
        time.sleep(20)
        if running("SkyrimSE.exe"):
            print(f"game still running; ending pid {game_pid}")
            subprocess.run(["taskkill", "/PID", str(game_pid), "/F"], capture_output=True)
    # MO2 syncs RootBuilder files and exits on its own after the game; it may crash on exit.
    for _ in range(45):
        if mo2.poll() is not None and not running("ModOrganizer.exe"):
            break
        time.sleep(2)
    else:
        print("WARNING: MO2 is still running; it was left alone")

    if game_pid is None:
        return "no game", report
    if menu or reached_main_menu(started):
        return "main menu", report
    return (STARTUP_CRASH if exited else "hung before main menu"), report


def main() -> int:
    sys.stdout.reconfigure(line_buffering=True)
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", default="all")
    ap.add_argument("--timeout", type=int, default=900)
    ap.add_argument("--model", default=os.environ.get("TINVAAK_MODEL", "sherpa-onnx-zipformer-small-en-2023-06-26"))
    ap.add_argument("--no-deploy", action="store_true")
    ap.add_argument("--no-parallax-fix", action="store_true",
                    help="turn Engine Fixes' parallax patch off for this run (see EF_CUSTOM)")
    args = ap.parse_args()

    for image in ("ModOrganizer.exe", "SkyrimSE.exe", "skse64_loader.exe"):
        if running(image):
            print(f"{image} is running; close it first (the tests launch the game themselves)")
            return 2
    if job_forbids_breakaway():
        print("this shell runs commands in a job object that forbids breakaway, so MO2 cannot start the game "
              "(ERROR_ACCESS_DENIED). Run the tests from a normal PowerShell or cmd window.")
        return 2

    games = ROOT / "tests" / "game"
    available = sorted(p for p in games.glob("*.json") if p.name != "fixture.json")
    if args.suite == "all":
        # Scripts marked "skipInAll" run only when named (see their description for why).
        scripts = [p for p in available if not json.loads(p.read_text(encoding="utf-8")).get("skipInAll", False)]
        skipped = [p.stem for p in available if p not in scripts]
        if skipped:
            print(f"not in 'all' (run by name): {', '.join(skipped)}")
    else:
        wanted = args.suite.split(",")
        scripts = [games / f"{w}.json" for w in wanted]
        missing = [s for s in scripts if not s.exists()]
        if missing:
            print(f"unknown suites: {[m.stem for m in missing]}; available: {[a.stem for a in available]}")
            return 2

    if not args.no_deploy:
        subprocess.run([sys.executable, str(ROOT / "tools" / "deploy.py"), "--dest", str(DEV_MOD), "--model", args.model, "--dev"],
                       check=True)

    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    run_dir = OUT / "game-runs" / stamp
    run_dir.mkdir(parents=True, exist_ok=True)
    ini = INSTANCE / "ModOrganizer.ini"
    selected = read_selected_profile(ini)
    overwrite = INSTANCE / "overwrite"
    overwrite_backup = run_dir / "overwrite-backup"
    manifest = snapshot_dir(overwrite, overwrite_backup)
    user_backup = run_dir / "user-backup"
    user_backup.mkdir()
    USER_DIR.mkdir(parents=True, exist_ok=True)
    kept = []
    for name in ("settings.json", "aliases.json", "library.json", "vocabulary.json"):
        for suffix in ("", ".bak"):
            f = USER_DIR / (name + suffix)
            if f.exists():
                shutil.copy2(f, user_backup / f.name)
                kept.append(f.name)
    # The game rotates Tinvaak.log at each launch (keeping two old ones), and Ultra writes to the
    # same folder: keep the logs from before this run, which may be from Michael's own play.
    logs_before = run_dir / "logs-before"
    for log in sorted(SKSE_DIR.glob("Tinvaak*.log")):
        logs_before.mkdir(exist_ok=True)
        shutil.copy2(log, logs_before / log.name)

    testrun = {
        "scripts": [str(s) for s in scripts],
        "fixture": str(games / "fixture.json"),
        "clipRoot": str(ROOT / "tests" / "harness"),
        "report": str(REPORT),
        "quit": True,
    }
    (USER_DIR / "testrun.json").write_text(json.dumps(testrun, indent=2), encoding="utf-8")
    if REPORT.exists():
        REPORT.unlink()

    print(f"launching Skyrim via MO2 ({PROFILE}): {len(scripts)} script(s)")
    ef_override = engine_fixes_override_on() if args.no_parallax_fix else False
    if ef_override:
        print("  Engine Fixes' parallax patch is off for this run")
    elif EF_CUSTOM.exists():
        print(f"  note: {EF_CUSTOM} is already there, and Engine Fixes reads it")
    report = None
    try:
        for attempt in (1, 2):
            started = datetime.now()
            outcome, report = launch_once(args.timeout, len(scripts))
            events = []
            if outcome == STARTUP_CRASH:
                time.sleep(3)  # Windows writes the Application Error event a moment after the exit
                events = crash_events(started)
            log_startup("run_game_tests", started, outcome, events)
            if outcome != STARTUP_CRASH or attempt == 2:
                break
            print(f"the game crashed before the main menu ({'; '.join(events) or 'no event logged'}); "
                  "launching once more (spike S8)")
    finally:
        (USER_DIR / "testrun.json").unlink(missing_ok=True)
        if ef_override:
            EF_CUSTOM.unlink(missing_ok=True)
        notes = restore_overwrite(overwrite, overwrite_backup, manifest, run_dir / "overwrite-captures")
        for n in notes:
            print("  " + n)
        restore_selected_profile(ini, selected)
        for name in kept:
            shutil.copy2(user_backup / name, USER_DIR / name)
        for name in ("settings.json", "aliases.json", "library.json", "vocabulary.json"):
            if name not in kept and (USER_DIR / name).exists():
                (USER_DIR / name).unlink()

    if REPORT.exists():
        report = json.loads(REPORT.read_text(encoding="utf-8"))
        shutil.copy2(REPORT, run_dir / REPORT.name)
    for log in ("Tinvaak.log", "TinvaakListener.log"):
        if (SKSE_DIR / log).exists():
            shutil.copy2(SKSE_DIR / log, run_dir / log)
    for line in startup_summary():
        print(f"startup log: {line}")
    if not report:
        print(f"no report; logs copied to {run_dir}")
        return 3
    print(f"\n{report['passed']} passed, {report['failed']} failed  (listener: {report.get('listener')}, restarts {report.get('listenerRestarts')})")
    for s in report["scripts"]:
        print(f"  {s['name']:14} {s['passed']:3} passed {s['failed']:3} failed  ({s['seconds']:.0f} s)")
        for st in s["steps"]:
            if not st["ok"]:
                print(f"      step {st['index']:3} {st['kind']:12} {st['message']}  :: {st['detail'][:110]}")
    print(f"\nrun folder: {run_dir}")
    return 0 if report["failed"] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
