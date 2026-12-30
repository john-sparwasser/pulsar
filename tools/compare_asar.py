"""Compare fresh macOS CLI processes on the local Pipe Dream AddmusicK 1.0.5 corpus."""

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import tempfile
import time
from pathlib import Path
from statistics import median

CORPUS = (
    "cal.mml",
    "click.mml",
    "ct_fanfare_2.opt.mml",
    "dv.mml",
    "dv2.mml",
    "dv3.mml",
    "ek.mml",
    "exp.mml",
    "exp2.mml",
    "exp3.mml",
    "rt_ct.mml",
    "rt_exp2.mml",
    "ww_solo.mml",
)


def prepare(root, fixture, asar, empty):
    for folder in ("asm", "samples", "music", "1DF9", "1DFC"):
        shutil.copytree(fixture / folder, root / folder)
    for name in (
        "Addmusic_list.txt",
        "Addmusic_sound effects.txt",
        "Addmusic_sample groups.txt",
    ):
        shutil.copyfile(fixture / name, root / name)
    if empty:
        (root / "Addmusic_sound effects.txt").write_text("SFX1DF9:\nSFX1DFC:\n")
    for port in ("1DF9", "1DFC"):
        (root / "SPCs" / port).mkdir(parents=True)
    # AddmusicK opens ./libasar.dylib. amk-next uses the versioned install name.
    for alias in ("libasar.dylib", "libasar.3.dylib"):
        (root / alias).symlink_to(asar)
    return dict(os.environ, DYLD_LIBRARY_PATH=str(root))


def invoke(root, env, exe, names, trace=False):
    for old in (root / "SPCs").glob("*.spc"):
        old.unlink()
    command = [exe, "-norom", "-noblock", *names]
    start = time.perf_counter_ns()
    result = subprocess.run(
        command,
        cwd=root,
        env=dict(env, DYLD_PRINT_LIBRARIES="1") if trace else env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        timeout=60,
        check=False,
    )
    elapsed = (time.perf_counter_ns() - start) / 1_000_000
    log = result.stdout.decode(errors="replace")
    files = list((root / "SPCs").glob("*.spc"))
    if (
        result.returncode
        or len(files) != len(names)
        or any(f.stat().st_size != 0x10200 for f in files)
    ):
        raise RuntimeError(
            f"{exe.name} failed to export {len(names)} SPCs\n{log[-1200:]}"
        )
    if trace:
        libraries = [
            line.split("> ", 1)[-1] for line in log.splitlines() if "libasar" in line
        ]
        if not libraries or not all(
            Path(lib).samefile(root / "libasar.dylib") for lib in libraries
        ):
            raise RuntimeError(
                f"Cannot confirm {exe.name} loaded the specified Asar: {libraries}"
            )
    return elapsed, log


def verify(root, env, stock, candidate, address):
    _, log = invoke(root, env, stock, CORPUS, trace=True)
    if "Success!" not in log or "AddmusicK version 1.0.5" not in log:
        raise RuntimeError("Expected a successful AddmusicK 1.0.5 run")
    sizes = dict(
        re.findall(r"^(.+?\.mml): .*?0x([0-9A-Fa-f]+) bytes", log, re.MULTILINE)
    )
    expected = {}
    for name in CORPUS:
        spc = (root / "SPCs" / (name.split(".")[0] + ".spc")).read_bytes()
        offset = 0x100 + address
        expected[name] = spc[offset : offset + int(sizes[name], 16)]
    invoke(root, env, candidate, CORPUS, trace=True)
    for name in CORPUS:
        spc = (root / "SPCs" / Path(name).with_suffix(".spc")).read_bytes()
        # Drivers differ. Check the embedded song at its actual base and relink to AMK's address.
        actual = int.from_bytes(spc[0x4F0:0x4F2], "little")
        for base in (actual, address):
            data = bytes.fromhex(
                subprocess.check_output(
                    [candidate, "--mml", "music/" + name, f"{base:X}"],
                    cwd=root,
                    env=env,
                    text=True,
                )
            )
            if (
                base == actual
                and spc[0x100 + actual : 0x100 + actual + len(data)] != data
            ):
                raise RuntimeError(f"{name}: unexpected amk-next SPC song bytes")
            if base == address and data != expected[name]:
                raise RuntimeError(f"{name}: different song bytes at ${base:04X}")
    print(
        f"{len(expected)} tracks matched, {sum(map(len, expected.values())):,} bytes at ${address:04X}"
    )


def measure(root, env, programs, names, rounds):
    times = [[], []]
    for i in range(rounds + 2):
        for index in (0, 1) if i % 2 == 0 else (1, 0):
            elapsed, log = invoke(root, env, programs[index], names)
            if index == 0 and "Success!" not in log:
                raise RuntimeError(log[-1200:])
            if i >= 2:
                times[index].append(elapsed)
    a, b = map(median, times)
    print(
        f"{names[0] if len(names) == 1 else 'batch':10} {a:8.2f} ms {b:8.2f} ms {a / b:6.2f}x",
        flush=True,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "fixture", type=Path, help="local AddmusicK test directory with 13 MML files"
    )
    parser.add_argument("asar", type=Path, help="stock libasar.dylib")
    parser.add_argument("candidate", type=Path, help="Release amk-next executable")
    parser.add_argument("--stock", type=Path, help="defaults to FIXTURE/addmusick")
    parser.add_argument("--rounds", type=int, default=21)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    stock = (args.stock or args.fixture / "addmusick").resolve(strict=True)
    candidate = args.candidate.resolve(strict=True)
    asar = args.asar.resolve(strict=True)
    print("Asar SHA-256", hashlib.sha256(asar.read_bytes()).hexdigest())
    print(
        f"Median of {args.rounds} runs after two warm-ups. Columns: AddmusicK, amk-next, ratio."
    )
    # Fixed origins from the stock 1.0.5 driver and these two manifests.
    for empty, address in [(False, 0x238D), (True, 0x19C5)]:
        with tempfile.TemporaryDirectory() as work:
            root = Path(work).resolve()
            env = prepare(root, args.fixture, asar, empty)
            print("Empty effect lists" if empty else "Original lists")
            verify(root, env, stock, candidate, address)
            for names in [("cal.mml",), ("dv.mml",), CORPUS]:
                measure(root, env, (stock, candidate), names, args.rounds)


if __name__ == "__main__":
    main()
