#!/usr/bin/env python
# Tools/extract_sounds.py — TASK C5B: offline ogg payload extraction.
#
# Copies every DISTINCT ogg object referenced by G:/minecraftunreal/mc264-data/soundfiles.tsv
# (kind=file rows; 5,211 distinct per C5 run 2026-12-20, QWEN4-REPORT.md) from the Prism
# Launcher object store:
#   %APPDATA%/PrismLauncher/assets/objects/<hash[:2]>/<hash>
# to:
#   G:/minecraftunreal/mc264-data/sounds/<hash[:2]>/<hash>.ogg
# (mirrors store layout; events map to hashes via the tsv + MCSounds.generated.h).
#
# Behavior:
# - Idempotent / re-runnable: existing dest files with matching sha1 are skipped+logged;
#   dest files with wrong sha1 are re-copied from source.
# - Verifies sha1 (and tsv size_bytes) of every dest file after copy/skip; fails loud on mismatch.
# - Fails loud (exit 1, lists all) on missing source objects. Never deletes anything in the store.
# - Offline, local only. PYTHONIOENCODING=utf-8.
#
# Usage: PYTHONIOENCODING=utf-8 python Tools/extract_sounds.py

import hashlib
import os
import random
import shutil
import sys

TSV = r"G:/minecraftunreal/mc264-data/soundfiles.tsv"
STORE = r"%APPDATA%/PrismLauncher/assets/objects"
DST = r"G:/minecraftunreal/mc264-data/sounds"


def fail(msg):
    print("FAIL: " + msg)
    sys.exit(1)


def sha1_file(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_tsv():
    """Return {sha1: (size_bytes, example_event, example_name)} from kind=file rows."""
    objects = {}
    n_rows = 0
    n_file = 0
    n_event = 0
    with open(TSV, "r", encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            cols = line.split("\t")
            if len(cols) != 5:
                fail("tsv row with %d cols: %r" % (len(cols), line))
            event, kind, name, sha1, size = cols
            if event == "event" and kind == "kind":
                continue  # header
            n_rows += 1
            if kind == "file":
                n_file += 1
                if len(sha1) != 40 or any(c not in "0123456789abcdef" for c in sha1):
                    fail("bad sha1 %r for event %s" % (sha1, event))
                size = int(size)
                if size <= 0:
                    fail("bad size %d for event %s" % (size, event))
                if sha1 not in objects:
                    objects[sha1] = (size, event, name)
            elif kind == "event":
                n_event += 1
            else:
                fail("unknown kind %r for event %s" % (kind, event))
    print("tsv: %d data rows (%d file, %d event refs), %d distinct ogg objects"
          % (n_rows, n_file, n_event, len(objects)))
    return objects


def main():
    objects = parse_tsv()

    # Pass 1: fail loud on missing source objects before copying anything.
    missing = []
    for sha1 in objects:
        src = os.path.join(STORE, sha1[:2], sha1)
        if not os.path.isfile(src):
            missing.append(sha1)
    if missing:
        print("FAIL: %d missing source objects in store:" % len(missing))
        for sha1 in sorted(missing):
            exp_size, event, name = objects[sha1]
            print("  %s (%s <- %s, %d B)" % (sha1, event, name, exp_size))
        sys.exit(1)
    print("source check: %d/%d objects present in store, 0 missing" % (len(objects), len(objects)))

    # Pass 2: copy (idempotent) + verify sha1 and size of every dest file.
    os.makedirs(DST, exist_ok=True)
    copied = 0
    copied_bytes = 0
    skipped = 0
    recopied = 0
    total_expected = sum(s for s, _, _ in objects.values())
    for sha1, (exp_size, event, name) in sorted(objects.items()):
        src = os.path.join(STORE, sha1[:2], sha1)
        dest_dir = os.path.join(DST, sha1[:2])
        dest = os.path.join(dest_dir, sha1 + ".ogg")
        if os.path.isfile(dest):
            got = sha1_file(dest)
            if got == sha1:
                skipped += 1
                print("SKIP  %s (%s <- %s, %d B, sha1 ok)" % (sha1, event, name, exp_size))
                continue
            # Wrong content already at dest: re-copy over it.
            recopied += 1
            print("RECOPY %s (dest sha1 %s != expected)" % (sha1, got))
        else:
            os.makedirs(dest_dir, exist_ok=True)
            shutil.copyfile(src, dest)
            copied += 1
        got_size = os.path.getsize(dest)
        if got_size != exp_size:
            fail("dest size %d != tsv size %d for %s (%s)" % (got_size, exp_size, sha1, event))
        got = sha1_file(dest)
        if got != sha1:
            fail("dest sha1 %s != expected %s for %s (%s)" % (got, sha1, sha1, event))
        copied_bytes += got_size
        print("COPY  %s (%s <- %s, %d B, sha1 verified)" % (sha1, event, name, got_size))

    print("---")
    print("distinct objects: %d (expected 5,211 per C5)" % len(objects))
    print("newly copied: %d (%d bytes)" % (copied, copied_bytes))
    print("re-copied (bad dest fixed): %d" % recopied)
    print("skipped (existing, sha1 ok): %d" % skipped)
    print("sha1-verified dest files: %d/%d, 0 missing, 0 mismatches" % (copied + recopied + skipped, len(objects)))
    print("expected distinct payload total: %d bytes" % total_expected)

    # G3-style spot checks: 5 random files, sha1 re-verify + OGG magic.
    picks = random.sample(sorted(objects), 5)
    print("--- random spot-check (5):")
    ok = 0
    for sha1 in picks:
        dest = os.path.join(DST, sha1[:2], sha1 + ".ogg")
        got = sha1_file(dest)
        with open(dest, "rb") as f:
            magic = f.read(4)
        passed = got == sha1 and magic == b"OggS"
        ok += passed
        print("%s %s sha1=%s magic=%r (%s <- %s)"
              % ("PASS" if passed else "FAIL", sha1, got, magic,
                 objects[sha1][1], objects[sha1][2]))
    if ok != 5:
        fail("spot-check %d/5 passed" % ok)

    print("C5B extract_sounds done: %d objects, %d newly copied (%d bytes), spot-check 5/5 PASS"
          % (len(objects), copied, copied_bytes))


if __name__ == "__main__":
    main()