#!/usr/bin/env python3
"""Edit the arena's tuning values (include/autobattler/game/abTuning.h) from the command line.

  python tools/autobattler/tune.py list                 show every value
  python tools/autobattler/tune.py set MODEL_FILL 0.7   change a value (the AB_ prefix is optional)
  python tools/autobattler/tune.py size 56 250          boss-giant size of enemy id 56 (percent)
  python tools/autobattler/tune.py size 56              show what a unit is set to
  python tools/autobattler/tune.py preset 6             shortcut for: set FIRST_PRESET 6

Changes are plain edits to the header: look at them with `git diff`, undo with
`git checkout include/autobattler/game/abTuning.h`. Rebuild afterwards:
  python tools/autobattler/build_arena.py
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEADER = os.path.join(ROOT, "include", "autobattler", "game", "abTuning.h")

DEFINE = re.compile(r"^(#define\s+)(AB_[A-Z0-9_]+)(\s+)([-+0-9.]+f?)(\s*(?://.*)?)$")
SIZE_ROW = re.compile(r"(\{\s*)(-?\d+)(\s*,\s*)(\d+)(\s*\},?\s*/\*\s*)([^*]*?)(\s*\*/)")


def read():
    with open(HEADER, newline="") as f:
        return f.read()


def write(text):
    with open(HEADER, "w", newline="") as f:
        f.write(text)


def values(text):
    out = []
    for line in text.splitlines():
        m = DEFINE.match(line)
        if m:
            out.append((m.group(2), m.group(4)))
    return out


def sizes(text):
    return [(int(m.group(2)), int(m.group(4)), m.group(6).strip()) for m in SIZE_ROW.finditer(text)]


def cmd_list():
    text = read()
    print("Values (change with: tune.py set NAME VALUE):")
    for name, val in values(text):
        print("  %-24s %s" % (name[3:], val))
    print("\nBoss-giant sizes in percent (change with: tune.py size ENEMY_ID PERCENT):")
    for eid, pct, name in sizes(text):
        if eid >= 0:
            print("  %3d  %-24s %d" % (eid, name, pct))
    print("\nOpen include/autobattler/game/abTuning.h to read what each value does.")


def clean_number(val):
    if not re.fullmatch(r"[-+]?\d+(\.\d+)?f?", val):
        sys.exit("'%s' is not a number" % val)
    return val


def cmd_set(name, val):
    name = name.upper()
    if not name.startswith("AB_"):
        name = "AB_" + name
    val = clean_number(val)
    text = read()
    lines = text.split("\n")
    for i, line in enumerate(lines):
        m = DEFINE.match(line)
        if m and m.group(2) == name:
            old = m.group(4)
            if old.endswith("f") and "." not in val and not val.endswith("f"):
                val += ".0"
            if old.endswith("f") and not val.endswith("f"):
                val += "f"
            if not old.endswith("f") and val.endswith("f"):
                sys.exit("%s is a whole number setting; use e.g. 5, not %s" % (name[3:], val))
            lines[i] = m.group(1) + m.group(2) + m.group(3) + val + m.group(5)
            write("\n".join(lines))
            print("%s: %s -> %s" % (name[3:], old, val))
            return
    sys.exit("No value named %s. Run: tune.py list" % name[3:])


def cmd_size(eid, pct):
    text = read()
    rows = sizes(text)
    if pct is None:
        for r_eid, r_pct, r_name in rows:
            if r_eid == eid:
                print("%d %s: %d%%" % (eid, r_name, r_pct))
                return
        sys.exit("Enemy id %d has no boss-giant size (it uses the cost-based size). Add a line to AB_SIZE_BOSS_TABLE in abTuning.h." % eid)
    if not re.fullmatch(r"\d+", pct) or int(pct) <= 0:
        sys.exit("percent must be a whole number above 0")

    done = []

    def repl(m):
        if int(m.group(2)) == eid:
            done.append((m.group(6).strip(), m.group(4)))
            return m.group(1) + m.group(2) + m.group(3) + pct + m.group(5) + m.group(6) + m.group(7)
        return m.group(0)

    new = SIZE_ROW.sub(repl, text)
    if not done:
        sys.exit("Enemy id %d has no line in AB_SIZE_BOSS_TABLE. Add one above the { -1, 100 } line in abTuning.h." % eid)
    write(new)
    print("%d %s: %s%% -> %s%%" % (eid, done[0][0], done[0][1], pct))


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help", "help"):
        print(__doc__)
        return
    c = argv[1]
    if c == "list":
        cmd_list()
    elif c == "set" and len(argv) == 4:
        cmd_set(argv[2], argv[3])
    elif c == "size" and len(argv) in (3, 4):
        cmd_size(int(argv[2]), argv[3] if len(argv) == 4 else None)
    elif c == "preset" and len(argv) == 3:
        cmd_set("FIRST_PRESET", argv[2])
    else:
        print(__doc__)
        sys.exit(1)


if __name__ == "__main__":
    main(sys.argv)
