#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Static library needs of PortMaster's whole catalogue (development only;
docs/dev/emulation.md "PortMaster catalogue survey").

PortMaster has no list of the system libraries ports may rely on: ports are
built on Ubuntu and expect what the common firmwares ship. This reads every
ELF in every port zip (streamed, nothing kept), takes its DT_NEEDED, drops
what the port bundles itself and what nuubOS ships (the target rootfs, the
32-bit runtime's files.txt for armhf), and writes per port and per missing
soname what is left.

  tools/portmaster-survey/needed.py [--jobs N] OUT_DIR
Reads OUT_DIR/ports.json (run.sh start leaves it in output/portmaster-survey),
writes OUT_DIR/needed.jsonl (one port per line, resumable) and
OUT_DIR/needed-summary.txt.
"""
import json, os, shutil, struct, sys, tempfile, urllib.request, zipfile
from concurrent.futures import ThreadPoolExecutor

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
TARGET = os.path.join(REPO, "output/h700/target")
ARMHF_FILES = os.path.join(REPO, "tools/armhf-runtime/files.txt")


def elf_needed(data):
    """(machine, [DT_NEEDED]) of an ELF image, or None."""
    if data[:4] != b"\x7fELF":
        return None
    cls, end = data[4], data[5]
    if cls not in (1, 2) or end not in (1, 2):
        return None
    e = "<" if end == 1 else ">"
    try:
        if cls == 2:
            machine = struct.unpack_from(e + "H", data, 18)[0]
            shoff = struct.unpack_from(e + "Q", data, 40)[0]
            shentsize, shnum = struct.unpack_from(e + "HH", data, 58)
        else:
            machine = struct.unpack_from(e + "H", data, 18)[0]
            shoff = struct.unpack_from(e + "I", data, 32)[0]
            shentsize, shnum = struct.unpack_from(e + "HH", data, 46)
        secs = []
        for i in range(shnum):
            o = shoff + i * shentsize
            if cls == 2:
                _, typ, _, _, off, size, link = struct.unpack_from(e + "IIQQQQI", data, o)
            else:
                _, typ, _, _, off, size, link = struct.unpack_from(e + "IIIIIII", data, o)
            secs.append((typ, off, size, link))
        out = []
        for typ, off, size, link in secs:
            if typ != 6:  # SHT_DYNAMIC
                continue
            stroff = secs[link][1]
            step = 16 if cls == 2 else 8
            for p in range(off, off + size, step):
                tag, val = struct.unpack_from(e + ("qQ" if cls == 2 else "iI"), data, p)
                if tag == 0:
                    break
                if tag == 1:  # DT_NEEDED
                    s = data[stroff + val:data.index(b"\0", stroff + val)]
                    out.append(s.decode(errors="replace"))
        return machine, out
    except (struct.error, IndexError, ValueError):
        return None


def system_sonames():
    s64 = set()
    for d in ("lib", "usr/lib"):
        for n in os.listdir(os.path.join(TARGET, d)):
            if ".so" in n:
                s64.add(n)
    s32 = set()
    for line in open(ARMHF_FILES):
        parts = line.split()
        if parts and parts[0] in ("f", "l"):
            s32.add(os.path.basename(parts[1]))
    # The armhf loader and libc come with the runtime too.
    return s64, s32


def scan(name, url):
    req = urllib.request.Request(url, headers={"User-Agent": "portmaster-survey"})
    tmp = tempfile.NamedTemporaryFile(dir=os.environ.get("TMPDIR"), suffix=".zip")
    with urllib.request.urlopen(req, timeout=120) as r:
        shutil.copyfileobj(r, tmp, 1 << 20)
    tmp.flush()
    z = zipfile.ZipFile(tmp.name)
    bundled, elfs = set(), []
    for info in z.infolist():
        if info.is_dir() or info.file_size < 64 or info.file_size > 200 << 20:
            continue
        base = os.path.basename(info.filename)
        with z.open(info) as f:
            head = f.read(4)
        if head != b"\x7fELF":
            continue
        data = z.read(info)
        res = elf_needed(data)
        if not res:
            continue
        bundled.add(base)
        elfs.append((info.filename, res[0], res[1]))
    z.close()
    tmp.close()
    return {"name": name, "elfs": [{"path": p, "machine": m, "needed": n} for p, m, n in elfs],
            "bundled": sorted(bundled)}


def main():
    args = sys.argv[1:]
    jobs = 6
    if args[:1] == ["--jobs"]:
        jobs, args = int(args[1]), args[2:]
    out = args[0]
    cat = json.load(open(os.path.join(out, "ports.json")))["ports"]
    path = os.path.join(out, "needed.jsonl")
    done = set()
    if os.path.exists(path):
        done = {json.loads(l)["name"] for l in open(path)}
    todo = [(n, p["source"]["url"]) for n, p in sorted(cat.items()) if n not in done]
    with open(path, "a") as f, ThreadPoolExecutor(jobs) as ex:
        for n, res in zip([t[0] for t in todo], ex.map(lambda t: safe(*t), todo)):
            f.write(json.dumps(res) + "\n")
            f.flush()
    summarize(out, cat)


def safe(name, url):
    try:
        return scan(name, url)
    except Exception as e:  # network, bad zip: recorded, retried on the next run
        return {"name": name, "error": str(e)}


def summarize(out, cat):
    s64, s32 = system_sonames()
    miss64, miss32, per_port = {}, {}, {}
    for line in open(os.path.join(out, "needed.jsonl")):
        r = json.loads(line)
        if "error" in r:
            continue
        bundled = set(r["bundled"])
        m = set()
        for e in r["elfs"]:
            sysset, table = (s64, miss64) if e["machine"] == 183 else (s32, miss32) if e["machine"] == 40 else (None, None)
            if sysset is None:
                continue
            for so in e["needed"]:
                if so in bundled or so in sysset:
                    continue
                table.setdefault(so, set()).add(r["name"])
                m.add(("64" if e["machine"] == 183 else "32") + ":" + so)
        if m:
            per_port[r["name"]] = sorted(m)
    rtr = {n for n, p in cat.items() if p["attr"].get("rtr")}
    with open(os.path.join(out, "needed-summary.txt"), "w") as f:
        for title, table in (("aarch64", miss64), ("armhf", miss32)):
            f.write(f"== {title}: soname, ports needing it (ready to run), examples\n")
            for so, ports in sorted(table.items(), key=lambda kv: -len(kv[1])):
                f.write(f"{len(ports):4d} ({len(ports & rtr):3d})  {so}  {' '.join(sorted(ports)[:4])}\n")
        f.write(f"\n{len(per_port)} ports miss at least one library\n")
    print(open(os.path.join(out, "needed-summary.txt")).read()[:6000])


if __name__ == "__main__":
    main()
