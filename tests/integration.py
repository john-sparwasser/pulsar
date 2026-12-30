"""Exercise the CLI without distributing a ROM, songs, or sample packs."""
import pathlib
import struct
import subprocess
import sys
import tempfile

EXE = pathlib.Path(sys.argv[1]).absolute()


def run(*args, ok=True):
    p = subprocess.run([EXE, *args], cwd=root, capture_output=True, text=True, timeout=20)
    assert (p.returncode == 0 if ok else p.returncode == 1), (args, p.stdout, p.stderr)
    return p.stdout if ok else p.stderr


def word(buf, pos):
    return struct.unpack_from("<H", buf, pos)[0]


def fixture():
    rom = bytearray(0x80000)
    rom[0x7FD5] = 0x20
    rom[0x7FD7] = 9
    for offset, val in [(0xe8,0), (0xfd,0), (0x10e,0xb1), (0x148,0xd6), (0x159,0)]:
        rom[offset:offset+3] = bytes([0xa9,val,0x8d])
    rom[0x179:0x17c] = b'\xad\xfb\x1d'
    rom[0x14b3] = 0x15
    directory = struct.pack("<HH", 0x8100, 0x8100) * 20
    data = struct.pack("<HH",80,0x8000) + directory + struct.pack("<HH",9,0x8100) + brr[2:]
    rom[0x78000:0x78000+len(data)] = data
    return rom


with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    for directory in ("samples","music","1DF9"):
        (root / directory).mkdir()
    brr = b'\0\0' + bytes.fromhex('930123456789abcdef')
    (root / "samples/test.brr").write_bytes(brr)
    (root / "Addmusic_sample groups.txt").write_text('#default { "test.brr"! "test.brr" }')
    (root / "Addmusic_list.txt").write_text("Globals:\n01 global.txt\nLocals:\n0A test.txt\n0B same.txt\n")
    (root / "Addmusic_sound effects.txt").write_text("SFX1DF9:\n01 test.txt\n02 * test.txt\nSFX1DFC:\n")
    (root / "1DF9/test.txt").write_text("@1 r4")
    (root / "music/global.txt").write_text("#amk 2\n#0 r4")
    song = '#amk 2\n#spc { #title "Probe" }\n#0 @0 c4 r4'
    for name in ("test","same"):
        (root / f"music/{name}.txt").write_text(song)
    assert "2 distinct" in run("--check")
    assert "unchanged" in run("--bench", "3")
    assert run("--sfx","1DF9/test.txt").strip() == "DA0130C700"
    (root / "pause.txt").write_text("#asm pause { inc a : mov !PauseMusic,a }\n#jsr pause")
    assert run("--sfx","pause.txt").strip() == "FD0100"
    run("-norom","test.txt","same.txt")
    spc = (root / "SPCs/test.spc").read_bytes()
    assert spc == (root / "SPCs/same.spc").read_bytes()
    assert len(spc) == 0x10200 and spc.startswith(b"SNES-SPC700")
    assert spc[0x2e:0x34] == b'Probe\0'
    assert spc[0x6e:0x7e].rstrip(b'\0') == b'Pulsar'
    ram = spc[0x100:0x10100]
    start = word(spc, 0x25)
    assert 0x400 <= start < word(ram, 0x3fd) and any(ram[start:start+16])
    assert ram[0xf6] == 1
    directory = ram[0x3f4]*256
    assert word(ram, directory) == word(ram, directory+4)
    sample = word(ram, directory)
    assert ram[sample:sample+9] == brr[2:]
    base = word(ram, 0x3f0)
    assert base == directory+8
    assert ram[base:sample] == bytes.fromhex(run("--mml","music/test.txt",f"{base:X}"))
    run("--spc","music/test.txt","SPCs/test.spc",ok=False)
    assert (root / "SPCs/test.spc").read_bytes() == spc
    rom = fixture()
    (root / "base.sfc").write_bytes(rom)
    run("base.sfc","out.sfc")
    result = (root / "out.sfc").read_bytes()
    assert len(result) >= 0x100000 and b"STAR" in result[0x80000:]
    assert word(result, 0x7fdc) ^ word(result, 0x7fde) == 0xffff
    assert word(result, 0x7fde) == sum(result) & 0xffff
    assert result[0x179] == 0x22 and result[0x14b3] == 0x14
    assert ram[start:start+128] in result[0x80000:]
    assert (root / "base.sfc").read_bytes() == rom
    run("base.sfc","repeat.sfc")
    assert (root / "repeat.sfc").read_bytes() == result
    run("out.sfc","bad.sfc",ok=False)
    assert not (root / "bad.sfc").exists()
    (root / "base.smc").write_bytes(b'h'*512 + rom)
    run("base.smc","out.smc")
    assert (root / "out.smc").read_bytes() == b'h'*512 + result
    groups = root / "Addmusic_sample groups.txt"
    definitions = groups.read_text()
    groups.unlink()
    run("base.sfc", "stock.sfc")
    assert brr[2:] in (root / "stock.sfc").read_bytes()[0x80000:]
    groups.write_text(definitions)
    (root / "samples/test.brr").write_bytes(b"bad")
    assert "BRR" in run("--spc","music/test.txt","bad.spc",ok=False)
    assert not (root / "bad.spc").exists()
    (root / "samples/test.brr").write_bytes(b'\0\0'+bytes(9*4800)+brr[2:])
    (root / "music/test.txt").write_text("#amk 2\n#0 $F1 $0F $00 $00 r4")
    assert "echo buffer" in run("--spc","music/test.txt","bad.spc",ok=False)
    (root / "music/test.txt").write_text("#amk 2\n#0 [r4")
    assert "test.txt" in run("--check",ok=False)
    (root / "Addmusic_list.txt").write_text("Locals:\n01 ../x.txt")
    assert "invalid resource" in run("--check",ok=False)
