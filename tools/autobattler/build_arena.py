#!/usr/bin/env python3
"""Build the self-play arena and install it into disc/sys/main.dol, in one command.

  python tools/autobattler/build_arena.py                       configure, build, install
  python tools/autobattler/build_arena.py --set MODEL_FILL=0.7  change a value first (repeatable)
  python tools/autobattler/build_arena.py --size 56=300         change a boss-giant size first
  python tools/autobattler/build_arena.py --no-install          build only
  python tools/autobattler/build_arena.py --normal              build the normal game (no arena) and install it
  python tools/autobattler/build_arena.py --restore             put the original main.dol back
  python tools/autobattler/build_arena.py --dry-run             print what it would do

Run it from the repository root (the folder with configure.py). Values: tools/autobattler/tune.py list.
Then boot disc/sys/main.dol in Dolphin. Guide: docs/autobattler/OWNER_GUIDE.md
"""
import argparse
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

SRC_DOL = os.path.join(ROOT, "orig", "GPVE01", "sys", "main.dol")
BUILT_DOL = os.path.join(ROOT, "build", "GPVE01", "main.dol")
DISC_DOL = os.path.join(ROOT, "disc", "sys", "main.dol")
BACKUP_DOL = DISC_DOL + ".orig"


def run(cmd, dry):
    print("\n> " + " ".join(cmd))
    if dry:
        return
    if subprocess.call(cmd, cwd=ROOT) != 0:
        sys.exit("\nThat step failed (see the messages above). Nothing was installed.")


def fail(msg):
    sys.exit("\nERROR: " + msg)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--set", action="append", default=[], metavar="NAME=VALUE", help="change a tuning value first")
    ap.add_argument("--size", action="append", default=[], metavar="ID=PERCENT", help="change a boss-giant size first")
    ap.add_argument("--no-install", action="store_true", help="build only")
    ap.add_argument("--normal", action="store_true", help="build the normal game without the arena")
    ap.add_argument("--restore", action="store_true", help="put the original main.dol back and stop")
    ap.add_argument("--dry-run", action="store_true", help="print the steps without running them")
    args = ap.parse_args()

    if not os.path.exists(os.path.join(ROOT, "configure.py")):
        fail("Run this from the repository folder (the one with configure.py).")

    if args.restore:
        if not os.path.exists(BACKUP_DOL) and not args.dry_run:
            fail("No backup found at %s" % BACKUP_DOL)
        if not args.dry_run:
            shutil.copyfile(BACKUP_DOL, DISC_DOL)
        print("Restored the original main.dol.")
        return

    if not os.path.exists(SRC_DOL) and not args.dry_run:
        fail("%s is missing. The build needs the game's original main.dol there (see CLAUDE.md)." % SRC_DOL)

    if args.set or args.size:
        import tune
        for item in args.set:
            if "=" not in item:
                fail("--set wants NAME=VALUE, e.g. --set MODEL_FILL=0.7")
            name, val = item.split("=", 1)
            if not args.dry_run:
                tune.cmd_set(name, val)
            else:
                print("would set %s to %s" % (name, val))
        for item in args.size:
            if "=" not in item:
                fail("--size wants ID=PERCENT, e.g. --size 56=300")
            eid, pct = item.split("=", 1)
            if not args.dry_run:
                tune.cmd_size(int(eid), pct)
            else:
                print("would set size of %s to %s%%" % (eid, pct))

    cfg = [sys.executable, "configure.py", "--non-matching"]
    if not args.normal:
        cfg += ["--ab-selfplay", "--map"]
    run(cfg, args.dry_run)
    run([sys.executable, "-m", "ninja"], args.dry_run)

    if args.no_install:
        print("\nBuilt: %s (not installed)" % BUILT_DOL)
        return

    if not args.dry_run:
        if not os.path.exists(BUILT_DOL):
            fail("The build finished but %s is missing." % BUILT_DOL)
        if not os.path.isdir(os.path.dirname(DISC_DOL)):
            fail("%s does not exist. Extract the game disc to the disc folder first (see CLAUDE.md)." % os.path.dirname(DISC_DOL))
        if not os.path.exists(BACKUP_DOL) and os.path.exists(DISC_DOL):
            shutil.copyfile(DISC_DOL, BACKUP_DOL)
            print("\nBacked up the original to %s" % BACKUP_DOL)
        shutil.copyfile(BUILT_DOL, DISC_DOL)
    print("\nInstalled %s -> %s" % (BUILT_DOL, DISC_DOL))
    print("Now boot disc/sys/main.dol in Dolphin." + ("" if args.normal else " The arena starts by itself after the boot logos."))


if __name__ == "__main__":
    main()
