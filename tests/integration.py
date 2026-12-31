"""Exercise the CLI without distributing a ROM, songs, or sample packs."""
import pathlib
import struct
import subprocess
import sys
import tempfile

from fixture import brr, fixture

EXE = pathlib.Path(sys.argv[1]).absolute()


def run(*args, ok=True):
    p = subprocess.run([EXE, *args], cwd=root, capture_output=True, text=True, timeout=20, check=False)
    assert (p.returncode == 0 if ok else p.returncode == 1), (args, p.stdout, p.stderr)
    return p.stdout if ok else p.stderr


def word(buf, pos):
    return struct.unpack_from("<H", buf, pos)[0]


with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    version = run("--version").strip()
    assert version.startswith("Pulsar ") and version == run("--help").splitlines()[0]
    for directory in ("samples","music","1DF9"):
        (root / directory).mkdir()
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
    # The caller, list, project and ROM occupy four different directories.
    for directory in ("configs", "inputs", "tracks", "results", "project/music"):
        (root / directory).mkdir(parents=True)
    manifest = root / "configs/custom list.txt"
    manifest.write_text("Globals:\n01 tracks/global.txt\nLocals:\n0A tracks/level.txt\n0B standard.txt\n")
    (root / "project/Addmusic_list.txt").write_text("invalid default manifest")
    (root / "project/music/standard.txt").write_text("#amk 4\n#0 r4")
    (root / "tracks/kit.brr").write_bytes(brr)
    for name in ("global", "level"):
        (root / f"tracks/{name}.txt").write_text('#amk 4\n#samples { "kit.brr" }\n#0 r4')
    base_file = root / "inputs/clean game.smc"
    base_file.write_bytes(b'h'*512 + rom)
    named = ("--list", "configs/custom list.txt", "--rom", "inputs/clean game.smc", "--project", "project")
    assert "3 slots, 2 distinct" in run(*named, "--check")
    assert "unchanged" in run("--bench", "1", *named)
    run(*named, "-norom")
    assert brr[2:] in (root / "project/SPCs/level.spc").read_bytes()
    assert (root / "project/SPCs/standard.spc").exists()
    assert "clean game.pulsar.smc" in run(*named)
    named_result = (root / "clean game.pulsar.smc").read_bytes()
    assert named_result.startswith(b'h'*512) and brr[2:] in named_result[0x80200:]
    run("--output", "results/out.smc", "--project", "project", "--rom", base_file, "--list", manifest)
    assert (root / "results/out.smc").read_bytes() == named_result
    run("--project", "project", "--list", manifest, base_file, "positional.smc")
    assert (root / "positional.smc").read_bytes() == named_result
    assert "output must be new" in run(*named, ok=False)
    assert "output must be new" in run(*named, "--output", base_file, ok=False)
    assert base_file.read_bytes() == b'h'*512 + rom
    assert "missing.txt" in run("--list", "missing.txt", "--check", ok=False)
    assert "missing.sfc" in run("--rom", "missing.sfc", ok=False)
    assert "requires a path" in run("--list", "--rom", "base.sfc", ok=False)
    assert "duplicate --rom" in run(*named, "--rom", "base.sfc", ok=False)
    assert "too many ROM paths" in run(*named, "base.sfc", "extra.sfc", ok=False)
    assert "only for ROM insertion" in run("--check", "--output", "extra.sfc", ok=False)
    assert not (root / "extra.sfc").exists()
    manifest.write_text("Locals:\n")
    assert "empty song list" in run(*named, "--check", ok=False)
    manifest.write_text("Locals:\n01 ../escape.txt\n")
    assert "invalid resource" in run(*named, "--check", ok=False)

    # Without --project, prefer the caller's direct paths over music/ and the list's folder.
    (root / "global.txt").write_text("invalid song in working directory")
    assert "3 slots" in run("--check")
    manifest.write_text("Locals:\n01 global.txt\n")
    assert "global.txt" in run("--check", "--list", manifest, ok=False)
    (root / "global.txt").write_text("#amk 4\n#0 r4")
    assert "1 slots" in run("--check", "--list", manifest)
    run("--list", manifest, "--rom", "base.sfc")
    assert (root / "base.pulsar.sfc").exists()

    groups = root / "Addmusic_sample groups.txt"
    definitions = groups.read_text()
    groups.unlink()
    run("--rom", "inputs/clean game.smc", "--spc", "music/test.txt", "stock.spc")
    assert brr[2:] in (root / "stock.spc").read_bytes()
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

    # No echo allows data in the final page of ARAM. Even a zero-delay echo
    # setup writes there, so a song using it must still leave that page free.
    (root / "samples/test.brr").write_bytes(brr)
    path = root / "music/test.txt"
    patched = "#amk 4\n#option amk109hotpatch\n"
    pad = f"#pad ${0xff00-base:04X}\n"
    path.write_text(patched + pad + "#0 r4")
    run("--spc", path, "full.spc")
    full = (root / "full.spc").read_bytes()
    assert full[0x100+0xff00:0x100+0xff09] == brr[2:]
    for source in ("#amk 4\n" + pad + "#0 r4", patched + pad + "#0 $F1 $00 $00 $00 r4"):
        path.write_text(source)
        assert "echo buffer" in run("--spc",path,"bad.spc",ok=False)

    path.write_text(patched + pad + "#0 $FA $04 $80 r4")
    run("--spc", path, "explicit-dry.spc")

    # A cached compilation can be shared while each track has its own adjacent samples.
    for name, tone in (("first", brr), ("second", brr[:-1] + b"\x00")):
        kit = root / "music" / name / "kit"
        kit.mkdir(parents=True)
        (kit / "local.brr").write_bytes(tone)
        song_file = kit.parent / (name + ".txt")
        song_file.write_text(patched + '#path "kit"\n#samples { "local.brr" }\n#0 $FD $FE r4')
        run("--spc", song_file, name + ".spc")
    (root / "Addmusic_list.txt").write_text("Globals:\n01 first/first.txt\nLocals:\n02 second/second.txt\n")
    assert "1 distinct" in run("--check")
    run("-norom")
    for name in ("first", "second"):
        assert (root / f"{name}.spc").read_bytes() == (root / f"SPCs/{name}.spc").read_bytes()
    assert brr[2:] in (root / "first.spc").read_bytes()
    assert brr[2:] not in (root / "second.spc").read_bytes()
    run("base.sfc", "relative.sfc")
    groups.write_text(definitions + '\n#AMM { "EMPTY.brr"! }')
    (root / "samples/EMPTY.brr").write_bytes(b"")
    run("base.sfc", "placeholder.sfc")
    groups.write_text(definitions)

    # Exercise the actual patched ROM, including Asar's allocation and bank limits.
    manifest = root / "Addmusic_list.txt"
    manifest.write_text("Globals:\n01 global.txt\nLocals:\n02 test.txt\n")
    path.write_text(patched + "#0 r4")
    glob = root / "music/global.txt"
    glob.write_text(patched + '#samples { "absent.brr" }\n#0 r4')
    assert "absent.brr" in run("base.sfc", "missing.sfc", ok=False)
    assert not (root / "missing.sfc").exists()
    custom = bytes.fromhex("9301030507090b0d0f")
    (root / "samples/absent.brr").write_bytes(b"\0\0" + custom)
    run("base.sfc", "global.sfc")
    assert custom in (root / "global.sfc").read_bytes()[0x80000:]

    # 40 unique slots used to exceed 125 freespace allocations. Exercise all 254.
    slots = []
    for slot in range(1, 255):
        name = f"local{slot}.txt"
        (root / "music" / name).write_text(patched + f"#0 v{slot} r4")
        slots.append(f"{slot:02X} {name}\n")
    manifest.write_text("Locals:\n" + "".join(slots))
    run("base.sfc", "many.sfc")
    result = (root / "many.sfc").read_bytes()
    assert word(result, 0x7fde) == sum(result) & 0xffff
    for slot in (1, 40, 254):
        assert bytes([0xE7,slot,0x30,0x7F,0xC7,0]) in result[0x80000:]

    # Large identical uploads must share space and large unique ones must expand cleanly.
    path.write_text(patched + "#pad $4000\n#0 r4")
    manifest.write_text("Locals:\n" + "".join(f"{i:02X} test.txt\n" for i in range(1, 255)))
    run("base.sfc", "shared.sfc")
    assert (root / "shared.sfc").stat().st_size == 0x100000
    manifest.write_text("Locals:\n" + "".join(slots[:34]))
    for slot in range(1, 35):
        (root / "music" / f"local{slot}.txt").write_text(patched + f"#pad $4000\n#0 v{slot} r4")
    run("base.sfc", "expanded.sfc")
    expanded = (root / "expanded.sfc").read_bytes()
    assert len(expanded) >= 0x200000 and len(expanded) == 1024 << expanded[0x7fd7]
    assert word(expanded, 0x7fde) == sum(expanded) & 0xffff

    # Boot has no local music. Fill the end of ARAM with the last default
    # sample, which is safe when no global song can turn on echo.
    groups.write_text('#default { "test.brr" }')
    manifest.write_text("Locals:\n01 test.txt\n")
    path.write_text(patched + "#samples {}\n#0 r4")
    run("base.sfc", "boot.sfc")
    boot = (root / "boot.sfc").read_bytes()
    # Locate the upload of the 16-byte boot info record at ARAM $03F0.
    info = boot.index(struct.pack("<HHH", 16, 0x3f0, 0), 0x80000) + 4
    sample_start = (boot[info + 4] << 8) + 4
    blocks = (65536 - sample_start) // 9
    assert 0xff00 < sample_start + 9 * blocks <= 65536
    large = bytes(2 + 9 * (blocks - 1)) + brr[2:]
    (root / "samples/test.brr").write_bytes(large)
    run("base.sfc", "dry-boot.sfc")
    (root / "samples/test.brr").write_bytes(bytes(9) + large)
    assert "ARAM" in run("base.sfc", "oversize.sfc", ok=False)
