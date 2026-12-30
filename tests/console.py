"""Run the patched upload and NMI handlers on a synthetic LoROM in Mesen 2."""

import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from fixture import brr, fixture


def bootable_rom():
    rom = fixture()
    # Native mode, stack at $1FFF. Clear sound requests, call the real boot
    # hook, mark boot complete in $10 and wait for NMIs with interrupts enabled.
    reset = bytes.fromhex(
        "78 18 FB C2 30 A2 FF 1F 9A E2 30 9C 00 42 A2 10 74 00 CA 10 FB "
        "9C F9 1D 9C FA 1D 9C FB 1D 9C FC 1D 20 E8 80 "
        "A9 55 85 10 A9 80 8D 00 42 CB 80 FD"
    )
    rom[: len(reset)] = reset
    # Save full registers, acknowledge NMI, run hook at $8179, restore at $81AA.
    pre = bytes.fromhex("08 C2 30 48 DA 5A E2 30 AD 10 42")
    post = bytes.fromhex("C2 30 7A FA 68 28 40")
    rom[0x179 - len(pre) : 0x179] = pre
    rom[0x1AA : 0x1AA + len(post)] = post
    struct.pack_into("<H", rom, 0x7FEA, 0x8179 - len(pre))
    struct.pack_into("<H", rom, 0x7FFC, 0x8000)
    rom[0x7FC0:0x7FD5] = b"PULSAR TEST".ljust(21)
    return rom


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    (root / "base.sfc").write_bytes(bootable_rom())
    (root / "music").mkdir()
    (root / "samples").mkdir()
    (root / "samples/end.brr").write_bytes(brr[:-1] + b"\xee")
    (root / "Addmusic_list.txt").write_text(
        "Globals:\n"
        + "".join(f"{i:02X} dry.txt\n" for i in range(1, 53))
        + "Locals:\n40 wet.txt\n"
    )
    prefix = "#amk 4\n#option amk109hotpatch\n"
    (root / "music/dry.txt").write_text(prefix + "#0 r1")
    (root / "music/wet.txt").write_text(
        prefix + '#samples { #default "end.brr" }\n#pad $4000\n'
        "#7 $EF $30 $80 $30 $F1 $0F $20 $01 @0 c1"
    )
    subprocess.run(
        [sys.argv[1], "base.sfc", "test.sfc"], cwd=root, check=True, timeout=20
    )
    result = subprocess.run(
        [
            sys.argv[2],
            "--testrunner",
            "test.sfc",
            str(Path(__file__).with_suffix(".lua").resolve()),
            "--timeout=15",
        ],
        cwd=root,
        timeout=25,
        check=False,
    )
    # Distinguish our Lua success signal from a GUI process exiting without running the script.
    if result.returncode != 42:
        sys.exit(
            f"Mesen probe failed with code {result.returncode}. See tests/console.lua."
        )
