# Pulsar

A C++23 compiler and ROM inserter for AddmusicK projects. This early version targets
AddmusicK 1.0.5 song data and supports selected 1.0.9 features. It uses a sound
driver derived from Pipe Dream and calls Quasar in process. It includes no ROM, stock music pack or AddmusicK executable.

[Integrate Pulsar into your project](INTEGRATION.md) with the CLI, Python, C, C++ or .NET.
The release includes working examples.

## Downloads

Download [Pulsar 0.1.0 Preview 1](https://github.com/john-sparwasser/pulsar/releases/tag/v0.1.0-preview.1).
For newer commits, open a successful [Pulsar build](https://github.com/john-sparwasser/pulsar/actions/workflows/build.yml?query=branch%3Amain)
and choose an artifact. GitHub requires sign-in for Actions downloads.

| Platform | Archive |
| --- | --- |
| Windows x64 | `Pulsar-win-x64.zip` |
| macOS 14 or later, Apple Silicon and Intel | `Pulsar-macos-universal.tar.gz` |
| Linux x64, built on Ubuntu 24.04 | `Pulsar-linux-x64.tar.gz` |

Extract the whole archive. Keep the shared libraries beside the executable.
Run `.\pulsar.exe --help` in PowerShell or `./pulsar --help` on macOS and Linux.
The Windows builds are unsigned. The Mac builds use ad hoc signatures without Apple notarization.

## Build

Use CMake 3.25 or later and a C++23 toolchain. Place a checkout of
[Quasar](https://github.com/john-sparwasser/quasar/tree/ed02c322fe85524e843a13eea1719d3f459ffae9)
at `../quasar`. For another location, add `-DQUASAR_DIR=/path/to/quasar` to the first command.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
build/pulsar --help
```

Use `cmake --install build --config Release --prefix build/package` to collect
the CLI, libraries, bindings and licenses. A `v*` tag creates a draft GitHub
release with all three archives and SHA-256 checksums after the builds pass.

## Verification

Run `cmake --build build --target lint` with Python 3.8 or later installed.
The compiler flags discarded numeric operands. Driver lint checks DSP writes,
direct-page addressing, echo resets and upload guards. Run `ctest --test-dir build --output-on-failure` for the complete suite available on this machine.

- Native tests check 116 reference byte sequences, sound effects, ARAM boundaries and cache invalidation.
- Python integration tests insert songs into a synthetic LoROM and check slot counts,
  sample handling, ROM expansion and checksums.
- Game Music Emu tests measure pitch, stereo levels, silence and echo across multiple loops.
  Linux CI requires them. Use `-DPULSAR_REQUIRE_PLAYBACK=ON` to require them locally.
- If CMake finds Mesen 2, the console test runs a synthetic ROM through boot, a multi-frame
  upload and a switch from maximum echo delay to a dry global song. Set `-DMESEN=/path/to/Mesen`
  to select the executable. Close other Mesen instances before running this test.
- The .NET 10 SDK enables the managed binding test. CI also tests the extracted package.

The suite requires no game data. Physical hardware playback remains unverified.

### Test a local song collection

Use Python 3.8 or later. In the extracted release, replace `build/pulsar` with `./pulsar`.

```sh
python3 tools/check_library.py build/pulsar /path/to/project
```

The checker exports each `.txt` and `.mml` file under `music/` to a temporary SPC.
Use `--songs /path/to/folder` to test a different folder with the same project samples.
Keep each song's BRR files and subfolders together. Exclude unrelated text files.
To test downloaded packs directly, select a folder of ZIP files.

```sh
python3 tools/check_library.py build/pulsar /path/to/project --zips "$HOME/Downloads"
```

The checker scans ZIPs in that folder only. It uses temporary files for each pack.
It checks every `.mml` file and each `.txt` file with an Addmusic target directive.
It skips archives without song sources. It uses your project for stock sample groups.
It also reads sample group definitions from the pack. The ZIPs and project stay unchanged.

The checker reports failures and returns a nonzero exit code if any export fails.
It checks export only. Listen to the SPC separately to check playback.
Review diagnostics for private paths before sharing them.

## CLI

### Build a ROM with a custom song list

Start each build with the original base ROM. Pulsar writes a copy and refuses to overwrite existing files.

This command creates `base.pulsar.sfc` in the working directory.

```sh
pulsar --list list.txt --rom base.sfc
```

This example reads the list and ROM from separate folders and writes `game.sfc`.

```sh
pulsar --list config/list.txt --rom roms/base.sfc --output game.sfc
```

Pulsar resolves relative paths for `--list`, `--rom` and `--output` from the directory where you run it.
For example, if `config/list.txt` contains `0A tracks/level.txt`, Pulsar first checks `tracks/level.txt` in that directory.
If the file is missing, Pulsar checks `music/tracks/level.txt` in the project.

The project folder defaults to the working directory. Use `--project DIR` to select another folder for `music/`, samples and effects.
Without `--list`, Pulsar reads the project's `Addmusic_list.txt` and looks for songs only in its `music/` folder.
See the [custom list example](INTEGRATION.md#use-a-custom-song-list) for the file format.

### Command reference

Use `--list FILE` for ROM insertion, `--check`, `--bench` or `-norom` without individual song names.
Use `--rom FILE` to supply stock samples for SPC export.

| Command | Result |
| --- | --- |
| `pulsar --check [--list FILE]` | Compile the selected list and report the slot and compilation counts. |
| `pulsar --mml song.txt 238D` | Print the song bytes at a hexadecimal ARAM address. The default is 238D. |
| `pulsar --sfx effect.txt` | Print the effect bytes. |
| `pulsar --spc music/song.txt demo.spc` | Export a single SPC with the project's samples. |
| `pulsar -norom song.txt` | Read from `music/` and write to `SPCs/`. Omit the names to export all listed tracks. |
| `pulsar --list FILE --rom BASE [--output OUT]` | Insert the listed songs. By default, Pulsar adds `.pulsar` before the ROM extension and writes the copy in the working directory. |
| `pulsar base.sfc result.sfc` | Insert global and local songs and sound effects into a copy of the base ROM. |
| `pulsar --bench 20` | Time the first song build and 20 unchanged builds in one process. |

The ROM path accepts 512 KiB to 4 MiB SMW LoROM images with the original sound hooks.
It preserves a 512-byte copier header. It reads the stock samples and effects from the
base ROM. Project overrides use `Addmusic_sample groups.txt`, `samples/`,
`Addmusic_sound effects.txt`, `1DF9/` and `1DFC/`. For SPC export without a ROM, supply
the sample groups and BRR files a song needs, including the implicit `#default` group.

The positional form requires both ROM paths. Pulsar does not support SA-1, patch removal,
`.bnk` import, arbitrary inline effect assembly, `Addmusic_options.txt` or the full
AddmusicK flag set. The driver recognizes the pause and resume effect convention.
Text effects support octave, transposition and mono or stereo volume.
Unsupported effect commands such as `q` and `&` produce diagnostics.
Global songs keep their sample directories resident in ARAM.
Use SPC export to check sample layout and echo limits. The `--check` command only compiles songs.

## Song compatibility

Use `#amk 4` and place `#option amk109hotpatch` before any channel data.
Pulsar emits `$FA $7F $01`. The driver follows ties through loops and superloops
and writes GAIN before ADSR. Pulsar also handles single-note glissandos, rests
during arpeggios, fractional tuning resets on `$F3` and transposition during
`$DD` bends. Patched songs can use the last 256 bytes of ARAM when echo writes
are disabled for the song and all global songs sharing the image.

The compiler also accepts `#option nspcvtable`, `smwvtable`, `tempoimmunity`,
`noloop` and `dividetempo`. AMK 4 syntax includes volume and tempo fades
(`v`, `w`, `t`), remote resets (`(!!0)`, `(!!-1)`, `(!!1)`) and dotted or
exact default lengths (`l8.`, `l=24`). Pulsar uses its own SPC driver, so
playback can differ from AddmusicK.

Additional [1.0.9 features](https://github.com/KungFuFurby/AddMusicKFF/blob/1.0.9/readme_files/changelog.html)
include direct remote GAIN (`$FC`), hotpatch presets 0–7 (`$FA $7F`), individual flags
(`$FA $FE`), tremolo off (`$FD`) and pitch envelope off (`$FE`). The compiler accepts
a trailing `#amk 4` and octave changes in `$DD` targets. Use parser version 4 for beta syntax.
Pulsar does not implement user-defined hotpatch presets or reproduce every legacy driver quirk.
Pulsar uses the channel transposition inside loops for `#amk 4`.
For `#amk 2`, Pulsar first uses AddmusicK 1.0.5 loop tuning.
If that produces an invalid pitch inside a loop, Pulsar retries with channel transposition.

For individual samples, Pulsar checks the project sample folder and then the song folder.

## Library and performance

[The C++ API](include/pulsar/music.hpp) compiles songs to relocatable data. Keep a
`pulsar::Compiler` alive across builds to reuse compiled songs. It reads source files on
each call, compiles distinct changed inputs in parallel and invalidates the cache when
sample group sizes or filenames change. CLI processes do not share a cache. Quasar assembles the
SPC700 driver once per process and applies the SNES patch in memory.

Run `build/cache_test` to time 128 synthetic inputs, an unchanged rebuild, a single edit
and a sample group change. These timings include source reads and compilation. They
exclude file generation, assembly and ROM insertion.

[Pulsar.cs](bindings/Pulsar.cs) calls [the C API](include/pulsar/api.h) in
`pulsar_native` for single-song compilation with standard group sizes. The binding is
available for editor integration. Pipe Dream builds the compiler into its own native bridge.

## Source and licensing

The [MIT license](LICENSE) covers this project. The compiler, layout, drivers,
song mappings and tests derive from [Pipe Dream at 088c998](https://github.com/john-sparwasser/pipe-dream/tree/088c99849dcce6050a2ffc79d4ff74adb7563f09).
The byte comparisons come from its black-box AddmusicK tests.

[Quasar at ed02c32](https://github.com/john-sparwasser/quasar/tree/ed02c322fe85524e843a13eea1719d3f459ffae9)
is a modified build of Asar by Alcaro and contributors. It remains a separate,
replaceable shared library under [LGPL v3 or later](https://github.com/john-sparwasser/quasar/blob/quasar/LICENSE).
The build uses a local checkout. No Quasar binary is tracked here.
