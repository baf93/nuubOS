#!/usr/bin/env python3
"""Theme catalogue of nuubOS (docs/dev/theming.md "Sharing").

    tools/themes/make-catalog.py OUT_DIR [THEME_DIR ...]

Packs every theme folder (default: package/nuubos/nuubos-themes/store/*)
as <id>-<version>.nuubtheme (zip, compiled/ left out), checks it with the
theme compiler, writes OUT_DIR/catalog and signs it into OUT_DIR/catalog.sig
with the release key (tools/ota/release-key.py: asks the passphrase).
Upload the whole OUT_DIR to SourceForge files/themes/ and to the GitHub
release "themes"; consoles read it with nuubos-themestore.

NUUBOS_THEMES_NOSIGN=1 skips the signature (host tests sign with their key).
"""
import hashlib
import json
import os
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STORE = os.path.join(ROOT, "package", "nuubos", "nuubos-themes", "store")
BUILTINS = os.path.join(ROOT, "package", "nuubos", "nuubos-themes", "src", "themes")
COMPILER = os.environ.get("NUUBOS_THEME_BUILD") or os.path.join(ROOT, ".cache", "nuubos", "themec-target", "release", "nuubos-theme-build")


def field(v):
    s = str(v)
    if any(c in s for c in "\t\n"):
        sys.exit(f"[FAIL] tab or new line in {s!r}")
    return s


def pack(src, out):
    doc = json.load(open(os.path.join(src, "theme.json")))
    tid, version = doc["id"], str(doc["version"])
    check = subprocess.run([COMPILER, "--themes", BUILTINS, src, "--check"], capture_output=True, text=True)
    if check.returncode != 0:
        sys.exit(f"[FAIL] {tid}:\n{check.stdout}{check.stderr}")
    name = f"{tid}-{version}.nuubtheme"
    path = os.path.join(out, name)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for base, dirs, files in os.walk(src):
            dirs[:] = sorted(d for d in dirs if d != "compiled")
            for f in sorted(files):
                full = os.path.join(base, f)
                if os.path.islink(full):
                    sys.exit(f"[FAIL] link in {tid}: {full}")
                z.write(full, os.path.relpath(full, src))
    data = open(path, "rb").read()
    return "theme=" + "\t".join(map(field, (tid, version, doc["name"], doc.get("author", ""),
                                            doc.get("min_nuubos", "1.1"), len(data),
                                            hashlib.sha256(data).hexdigest(), name)))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    srcs = sys.argv[2:] or sorted(os.path.join(STORE, d) for d in os.listdir(STORE))
    lines = ["format=1"] + [pack(s, out) for s in srcs] + ["end=1"]
    cat = os.path.join(out, "catalog")
    with open(cat, "w") as fh:
        fh.write("\n".join(lines) + "\n")
    if os.environ.get("NUUBOS_THEMES_NOSIGN") != "1":
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ota", "release-key.py"), "sign", cat, cat + ".sig"], check=True)
    print("\n".join(lines))


if __name__ == "__main__":
    main()
