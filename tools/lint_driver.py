"""Pulsar-specific driver invariants. Addresses and opcodes are case insensitive."""

import re
import sys
from pathlib import Path


def instructions(source):
    label = ""
    for line, raw in enumerate(source.splitlines(), 1):
        code = raw.partition(";")[0].strip().lower()
        match = re.match(r"^(\w+):", code)
        if match:
            label = match[1]
            code = code[match.end() :]
        code = re.sub(r"^(?:[+-]+|\.\w+:)\s*", "", code.strip())
        if code:
            yield line, label, re.sub(r"\s+", "", code)


def lint_spc(source):
    addresses = {}
    previous = ""
    cleared = False
    for line, label, op in instructions(source):
        if match := re.fullmatch(r"(!\w+)=\$([\da-f]+)", op):
            addresses[match[1]] = int(match[2], 16)

        # MOV dp+X,Y and MOV dp+Y,X have no absolute addressing mode. Quasar
        # can silently shorten a channel array address such as $0380 to $80.
        if match := re.fullmatch(r"mov(!\w+|\$[\da-f]+)\+(x,y|y,x)", op):
            addr = match[1]
            value = (
                int(addr[1:], 16) if addr.startswith("$") else addresses.get(addr, 0)
            )
            if value > 255:
                yield line, "indexed register store truncates address to direct page"

        # FLG also holds the noise rate. Only full reset and shutdown own all bits.
        if op.startswith("%dspi($6c,") and label not in ("initdsp", "toipl"):
            yield line, "FLG literal overwrites noise rate or echo state"
        if op in ("callechoreset", "jmpechoreset") and label != "startsong":
            yield line, "reset echo only on a song change, never on a phrase jump"
        if label == "keyon":
            if op == "mov$f2,#$5c":
                cleared = False
            if op == "mov$f3,#$00" and previous == "mov$f2,#$5c":
                cleared = True
            previous = op
        else:
            cleared = False
            previous = ""
        if op in ("mov$f2,#$4c", "%dsp($4c)") and not cleared:
            yield line, "KON must follow a KOFF clear in KeyOn"


def lint_snes(source):
    routines = {}
    for line, label, op in instructions(source):
        routines.setdefault(label, []).append((line, op))
    for label in ("boot", "nmi"):
        ops = routines.get(label, [])
        for i, (line, op) in enumerate(ops):
            if op != "jsrupload":
                continue
            before = [cmd for _, cmd in ops[:i]]
            after = [cmd for _, cmd in ops[i + 1 :]]
            if label == "boot":
                for port in range(0x2140, 0x2144):
                    if f"stz${port:x}" not in after:
                        yield line, f"boot must clear upload port ${port:x}"
            else:
                # $FF is outside the slot range. Return from nested NMIs before
                # touching the upload ports, then restore the requested slot.
                guarded = before[:4] == ["ldx!loaded", "cpx#$ff", "bne+", "rtl"]
                marked = any(
                    before[j : j + 2] == ["lda#$ff", "sta!loaded"]
                    for j in range(len(before))
                )
                if not guarded or not marked or "sta!loaded" not in after:
                    yield (
                        line,
                        "guard the upload against a nested NMI and restore the loaded slot",
                    )


def main():
    root = Path(__file__).resolve().parents[1]
    errors = 0
    for path, lint in (("driver/main.asm", lint_spc), ("driver/snes.asm", lint_snes)):
        for line, message in lint((root / path).read_text(encoding="utf-8")):
            print(f"{path}:{line}: {message}", file=sys.stderr)
            errors += 1
    return int(errors != 0)


if __name__ == "__main__":
    sys.exit(main())
