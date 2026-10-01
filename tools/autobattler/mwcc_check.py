"""Compile-check files with the game's own Metrowerks compiler, without the disc.

    python tools/autobattler/mwcc_check.py src/autobattler/ab_combat.cpp ...
    python tools/autobattler/mwcc_check.py        (every .cpp under src/autobattler)

The normal build only writes its compile rules after splitting the original
main.dol, which cloud sessions don't have. This runs the same compiler with
the flags configure.py gives the autobattlerU library and writes objects to
build/mwcc_check/. On Linux the Windows compiler runs through wibo.

AB_SELFPLAY is always defined, as `configure.py --ab-selfplay` does, so the
self-play arena (src/autobattler/game/) and the #ifdef AB_SELFPLAY hooks in
game files are checked too, for example:

    python tools/autobattler/mwcc_check.py src/sysGCU/gameflow.cpp src/sysGCU/system.cpp \
        src/plugProjectKandoU/vsGameSection.cpp src/plugProjectYamashitaU/generalEnemyMgr.cpp
"""
import os, pathlib, platform, re, stat, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
BUILD = ROOT / "build"

FLAGS = [
    "-nodefaults", "-proc", "gekko", "-align", "powerpc", "-enum", "int", "-fp", "hardware",
    "-Cpp_exceptions", "off", "-w", "off", "-O4,p", "-inline", "auto",
    "-pragma", "cats off", "-pragma", "warn_notinlined off", "-maxerrors", "1", "-nosyspath",
    "-RTTI", "off", "-fp_contract", "on", "-str", "reuse", "-multibyte",
    "-i", "include", "-i", "include/stl", "-DVERSION_GPVE01",
    "-use_lmw_stmw", "on", "-str", "reuse,readonly", "-common", "on", "-lang=c++",
    "-DAB_SELFPLAY",
]


def tag(name):
    m = re.search(rf'config\.{name}_tag\s*=\s*"([^"]+)"', (ROOT / "configure.py").read_text(encoding="utf-8"))
    return m.group(1)


def fetch(tool, out, tool_tag):
    if not out.exists():
        subprocess.check_call([sys.executable, str(ROOT / "tools/download_tool.py"), tool, str(out), "--tag", tool_tag])


def compiler():
    fetch("compilers", BUILD / "compilers", tag("compilers"))
    mwcc = BUILD / "compilers" / "GC" / "2.6" / "mwcceppc.exe"
    if platform.system() == "Windows":
        return [str(mwcc)]
    wibo = BUILD / "tools" / "wibo"
    wibo.parent.mkdir(parents=True, exist_ok=True)
    fetch("wibo", wibo, tag("wibo"))
    wibo.chmod(wibo.stat().st_mode | stat.S_IEXEC)
    return [str(wibo), str(mwcc)]


def main(files):
    os.chdir(ROOT)
    if not files:
        files = sorted(str(p.relative_to(ROOT)) for p in (ROOT / "src/autobattler").rglob("*.cpp"))
    cc = compiler()
    out = BUILD / "mwcc_check"
    out.mkdir(parents=True, exist_ok=True)
    failed = 0
    for f in files:
        r = subprocess.run(cc + FLAGS + ["-c", f, "-o", str(out)], capture_output=True, text=True)
        text = (r.stdout + r.stderr).strip()
        if r.returncode:
            failed += 1
            print(f"FAIL {f}\n{text}\n")
        else:
            print(f"ok   {f}" + (f"\n{text}" if text else ""))
    print(f"{len(files) - failed}/{len(files)} compiled")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
