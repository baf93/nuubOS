#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Host regression test for pinyin matching through the SEARCH protocol."""
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

SRC = Path(__file__).resolve().parents[1] / "src"

def run_test(root, binary):
    run = root / "run"
    userdata = root / "userdata"
    share = root / "share"
    nes = userdata / "roms/nes"
    mame = userdata / "roms/mame"
    for path in (run, share, nes, mame):
        path.mkdir(parents=True)
    shutil.copyfile(SRC / "systems.conf", share / "systems.conf")
    for title in ("埋汰赛车", "English Game", "54. 重装机兵", "洛克人Ｘ４"):
        (nes / f"{title}.nes").write_bytes(b"fixture")
    (mame / "set.zip").write_bytes(b"fixture")
    meta = userdata / "library/metadata/mame/set.txt"
    meta.parent.mkdir(parents=True)
    meta.write_text("title=街头霸王\nplayers=2\n", encoding="utf-8")
    (run / "ui-ready").touch()

    def command(line):
        with socket.socket(socket.AF_UNIX) as sock:
            sock.settimeout(2)
            sock.connect(str(run / "libraryd.sock"))
            sock.sendall((line + "\n").encode())
            with sock.makefile("r", encoding="utf-8") as reply:
                lines = []
                for text in reply:
                    lines.append(text)
                    if text == "end=1\n" or text.startswith(("OK", "ERR")):
                        return "".join(lines)
            raise RuntimeError(f"Missing response terminator for {line}")

    def titles(spec):
        return [line.split("\t")[2] for line in command(f"SEARCH\t{spec}").splitlines()
                if line.startswith("game=")]

    def wait_games(count):
        for _ in range(60):
            try:
                status = command("STATUS").splitlines()
                if "scanning=0" in status and f"games={count}" in status:
                    return
            except (FileNotFoundError, ConnectionRefusedError):
                pass
            time.sleep(0.05)
        raise RuntimeError(f"Game library did not settle at {count} entries")

    with (root / "log").open("w") as log:
        proc = subprocess.Popen([binary], stderr=log)
        try:
            wait_games(5)
            for q in ("MTSC", "mtsc", "maitaisaiche", "mai tai sai che", "埋汰"):
                assert titles(f"q={q}") == ["埋汰赛车"], q
            assert titles("q=MTSC|system=snes") == []
            assert titles("q=english game") == ["English Game"]
            assert titles("q=czjb") == ["54. 重装机兵"]
            assert titles("q=lkrx4") == ["洛克人Ｘ４"]
            assert titles("q=jtbw|system=mame|players=2") == ["街头霸王"]
            assert titles("q=mnys") == []
            (nes / "模拟勇士.nes").write_bytes(b"new fixture")
            assert command("SCAN") == "OK\n"
            wait_games(6)
            assert titles("q=mnys") == ["模拟勇士"]
            assert titles("q=moniyongshi") == ["模拟勇士"]
            assert not (userdata / "library/search-aliases.tsv").exists()
        finally:
            proc.kill()
            proc.wait()
    print("[PASS] library pinyin search")

if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="nuub-pinyin-") as tmp:
        root = Path(tmp)
        binary = root / "libraryd"
        subprocess.check_call([os.environ.get("CC", "cc"), "-std=c11", "-D_GNU_SOURCE",
                               "-Wall", "-Wextra", "-Werror", f'-DRUN_ROOT="{root / "run"}"',
                               f'-DUSERDATA_ROOT="{root / "userdata"}"',
                               f'-DSHARE_ROOT="{root / "share"}"', f'-DSTATE_ROOT="{root / "state"}"',
                               str(SRC / "libraryd.c"), "-o", str(binary), "-lpthread"])
        run_test(root, binary)
