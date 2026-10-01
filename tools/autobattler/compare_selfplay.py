#!/usr/bin/env python3
"""Check a Dolphin log from the autobattler self-play arena.

    python tools/autobattler/compare_selfplay.py <dolphin.log> [expected.txt] [--strict]

The arena (built with `python configure.py --non-matching --ab-selfplay`) writes
lines starting with "AB " through OSReport. This script pulls those lines out of
a Dolphin log (dropping Dolphin's own prefix such as
"12:34:567 Core/HW/EXI/EXI_DeviceIPL.cpp:343 N[OSREPORT]: "), then:

- compares every "AB RESULT" line field by field with the expected file
  (default docs/autobattler/selfplay_expected.txt, the native `sim fight 1`)
  and prints PASS, DIFF, MISSING or EXTRA per preset;
- says whether "AB BOOT" and "AB SELFPLAY DONE" appeared;
- prints the SPAWN FAIL, ANIM MISSING and ENEMY HEAP lines and the warnings;
- on a crash, prints the crash log that follows "AB CRASH" and the last AB line.

If the log holds several boots, only the last one (from the last
"AB BOOT selfplay" line) is checked.

Exit status: 0 when every preset matches and the run reached AB SELFPLAY DONE,
1 on any mismatch, missing preset or unfinished run (with --strict, also on any
spawn failure, missing animation or warning), 2 when a file can't be read.
Python standard library only.
"""
import os
import re
import sys

REPO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
DEFAULT_EXPECTED = os.path.join(REPO, "docs", "autobattler", "selfplay_expected.txt")

# An AB record starts at "AB " followed by a capital letter, not after a letter
# (a digit is fine: two records glued together as "hp1=0AB PRESET ...").
RECORD_START = re.compile(r"(?<![A-Za-z_])AB (?=[A-Z])")
FIELD = re.compile(r"(\w+)=(-?\d+)")
# Lines outside the AB records that show the game crashed or panicked.
CRASH_HINT = re.compile(
    r"EXCEPTION OCCURRED|USER HALT|Memory Alloc Error|go to hell|kill dead enemy|"
    r"mismatch LOOP_START|\bin \"[^\"]+\" on\s*(line \d+)?\s*$|\bon line \d+"
)
CRASH_LOG_LINES = 80  # raw log lines shown after "AB CRASH"

WARN_KEYS = ("AB PUPPET LOST", "AB WARN", "AB CAMERA FAIL", "AB ENEMY SKIP", "AB BOARD WARN", "AB BOARD no onyon")


def read_lines(path):
    with open(path, "rb") as f:
        data = f.read()
    # Dolphin writes UTF-8; the game's own Japanese text may be anything, so never fail on it.
    text = data.decode("utf-8", errors="replace")
    return text.splitlines()


def extract_records(lines):
    """Returns [(line index, record text)] for every AB record in the log."""
    records = []
    for index, line in enumerate(lines):
        starts = [m.start() for m in RECORD_START.finditer(line)]
        for n, start in enumerate(starts):
            end = starts[n + 1] if n + 1 < len(starts) else len(line)
            text = line[start:end].strip()
            if text:
                records.append((index, text))
    # The same line logged twice in a row (for example by two Dolphin log types) counts once.
    deduped = []
    for index, text in records:
        if deduped and deduped[-1][1] == text and index - deduped[-1][0] <= 1:
            continue
        deduped.append((index, text))
    return deduped


def parse_result(text):
    """Fields of an "AB RESULT" line as a dict of ints, or None."""
    if not text.startswith("AB RESULT"):
        return None
    fields = dict((k, int(v)) for k, v in FIELD.findall(text))
    if "preset" not in fields:
        return None
    return fields


def read_expected(path):
    expected = {}
    order = []
    for line in read_lines(path):
        line = line.strip()
        fields = parse_result(line)
        if fields is None:
            continue
        preset = fields["preset"]
        if preset not in expected:
            order.append(preset)
        expected[preset] = (line, fields)
    return expected, order


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    flags = [a for a in argv[1:] if a.startswith("--")]
    if not args or "--help" in flags or "-h" in args or len(args) > 2:
        print(__doc__.strip())
        return 2
    strict = "--strict" in flags
    log_path = args[0]
    expected_path = args[1] if len(args) > 1 else DEFAULT_EXPECTED

    try:
        lines = read_lines(log_path)
    except OSError as e:
        print("cannot read the log: %s" % e)
        return 2
    try:
        expected, order = read_expected(expected_path)
    except OSError as e:
        print("cannot read the expected results: %s" % e)
        return 2
    if not expected:
        print("no AB RESULT lines in %s" % expected_path)
        return 2

    records = extract_records(lines)
    print("log:      %s (%d lines, %d AB lines)" % (log_path, len(lines), len(records)))
    print("expected: %s (%d presets)" % (expected_path, len(expected)))

    if not records:
        print()
        print("FAIL: no AB lines at all. Either OSReport never reached the log (check that the")
        print("OSReport log types are on and the log writes to a file), or this main.dol was not")
        print("built with --ab-selfplay. Crash hints in the log, if any:")
        for line in lines:
            if CRASH_HINT.search(line):
                print("  " + line.strip())
        return 1

    # Only the last boot.
    boots = [n for n, (_, text) in enumerate(records) if text.startswith("AB BOOT selfplay")]
    if len(boots) > 1:
        print("note:     %d boots in this log, checking the last one" % len(boots))
        first_line = records[boots[-1]][0]
        records = records[boots[-1]:]
    else:
        first_line = records[boots[0]][0] if boots else 0
    texts = [text for _, text in records]

    booted = any(t.startswith("AB BOOT") for t in texts)
    done = any(t.startswith("AB SELFPLAY DONE") for t in texts)
    crash_at = [index for index, text in records if text.startswith("AB CRASH")]
    print()
    print("AB BOOT:          %s" % ("yes" if booted else "NO"))
    print("AB SELFPLAY DONE: %s" % ("yes" if done else "NO"))
    if crash_at:
        print("AB CRASH:         YES (the crash log is printed below)")

    # Results.
    got = {}
    duplicates = []
    for text in texts:
        fields = parse_result(text)
        if fields is None:
            continue
        preset = fields["preset"]
        if preset in got and got[preset][1] != fields:
            duplicates.append(text)
        got.setdefault(preset, (text, fields))

    mismatches = 0
    print()
    print("Results (AB RESULT against %s):" % os.path.basename(expected_path))
    for preset in order:
        want_text, want = expected[preset]
        if preset not in got:
            print("  preset %d: MISSING   want: %s" % (preset, want_text))
            mismatches += 1
            continue
        have_text, have = got[preset]
        if have == want:
            print("  preset %d: PASS      %s" % (preset, have_text))
            continue
        mismatches += 1
        keys = sorted(set(want) | set(have), key=lambda k: list(want).index(k) if k in want else 99)
        diffs = ["%s=%s (want %s)" % (k, have.get(k, "none"), want.get(k, "none")) for k in keys if have.get(k) != want.get(k)]
        print("  preset %d: DIFF      %s" % (preset, ", ".join(diffs)))
        print("            have: %s" % have_text)
        print("            want: %s" % want_text)
    for preset in sorted(got):
        if preset not in expected:
            print("  preset %d: EXTRA     %s" % (preset, got[preset][0]))
            mismatches += 1
    for text in duplicates:
        print("  repeated with other values: %s" % text)
        mismatches += 1

    # Problems and heap use.
    def show(title, prefix):
        found = [t for t in texts if t.startswith(prefix)]
        print()
        print("%s: %d" % (title, len(found)))
        for t in found:
            print("  " + t)
        return len(found)

    spawn_fails = show("SPAWN FAIL", "AB SPAWN FAIL")
    anim_missing = show("ANIM MISSING", "AB ANIM MISSING")
    show("ENEMY HEAP", "AB ENEMY HEAP")
    warnings = [t for t in texts if t.startswith(WARN_KEYS)]
    print()
    print("Warnings: %d" % len(warnings))
    for t in warnings:
        print("  " + t)

    # Crash evidence outside the AB lines, from this boot on.
    hints = [line.strip() for line in lines[first_line:] if CRASH_HINT.search(line) and not RECORD_START.search(line)]
    if hints:
        print()
        print("Crash or panic lines:")
        for h in hints[:40]:
            print("  " + h)
    if crash_at:
        start = crash_at[-1]
        print()
        print("Crash log (%d lines after AB CRASH):" % CRASH_LOG_LINES)
        for line in lines[start : start + 1 + CRASH_LOG_LINES]:
            print("  " + line.rstrip())

    if not done:
        print()
        print("Last AB line: %s" % texts[-1])

    failed = mismatches > 0 or not done or not booted
    if strict and (spawn_fails or anim_missing or warnings):
        failed = True
    print()
    print(
        "%s: %d of %d presets match, %d spawn failures, %d missing animations, %d warnings%s"
        % (
            "FAIL" if failed else ("PASS with problems (see above)" if spawn_fails or anim_missing or warnings else "PASS"),
            len(order) - len([p for p in order if p not in got or got[p][1] != expected[p][1]]),
            len(order),
            spawn_fails,
            anim_missing,
            len(warnings),
            "" if done else ", run did not finish",
        )
    )
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
