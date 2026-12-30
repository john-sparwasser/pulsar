# Pulsar

A C++23 compiler and ROM inserter for AddmusicK projects. This early version targets
AddmusicK 1.0.5 song data. It uses Pipe Dream's independent sound driver and calls
Quasar in process. It includes no ROM, stock music pack or AddmusicK executable.

## Downloads

Open a successful [Pulsar build](https://github.com/john-sparwasser/pulsar/actions/workflows/build.yml?query=branch%3Amain)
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

The native tests cover 116 expected byte sequences, invalid input and cache invalidation.
CMake also enables CLI integration tests with Python 3, SPC playback with Game Music Emu,
and a binding test with the .NET 10 SDK. The integration test uses a synthetic LoROM.
In-game playback on a real project remains unverified.

## CLI

Run from the project folder or use `--project DIR` to set the root for manifests and
resources. Explicit input and output paths are relative to the working directory.
All output files must be new. Each ROM build starts from the original base ROM.

| Command | Result |
| --- | --- |
| `pulsar --check` | Compile the songs in `Addmusic_list.txt` and report the slot and compilation counts. |
| `pulsar --mml song.txt 238D` | Print the song bytes at a hexadecimal ARAM address. The default is 238D. |
| `pulsar --sfx effect.txt` | Print the effect bytes. |
| `pulsar --spc music/song.txt demo.spc` | Export a single SPC with the project's samples. |
| `pulsar -norom song.txt` | Read from `music/` and write to `SPCs/`. Omit the names to export all listed tracks. |
| `pulsar base.sfc result.sfc` | Insert global and local songs and sound effects into a copy of the base ROM. |
| `pulsar --bench 20` | Time the first song build and 20 unchanged builds in one process. |

The ROM path accepts 512 KiB to 4 MiB SMW LoROM images with the original sound hooks.
It preserves a 512-byte copier header. It reads the stock samples and effects from the
base ROM. Project overrides use `Addmusic_sample groups.txt`, `samples/`,
`Addmusic_sound effects.txt`, `1DF9/` and `1DFC/`. For SPC export without a ROM, supply
the sample groups and BRR files a song needs, including the implicit `#default` group.

This version requires an explicit output ROM path. It does not support SA-1, patch removal,
`.bnk` import, arbitrary inline effect assembly, `Addmusic_options.txt` or the full
AddmusicK flag set. The driver recognizes the pause and resume effect convention.
Use SPC export to check sample layout and echo limits. The `--check` command only compiles songs.

## Library and performance

[The C++ API](include/pulsar/music.hpp) compiles songs to relocatable data. Keep a
`pulsar::Compiler` alive across builds to reuse compiled songs. It reads source files on
each call, compiles distinct changed inputs in parallel and invalidates the cache when
sample group sizes change. CLI processes do not share a cache. Quasar assembles the
SPC700 driver once per process and applies the SNES patch in memory.

Run `build/cache_test` to time 128 synthetic inputs, an unchanged rebuild, a single edit
and a sample group change. These timings include source reads and compilation. They
exclude file generation, assembly and ROM insertion.

[Pulsar.cs](bindings/Pulsar.cs) calls [the C API](include/pulsar/api.h) in
`pulsar_native` for single-song compilation with standard group sizes. The binding is
available for editor integration. Pipe Dream still uses its existing compiler.

## Source and licensing

The [MIT license](LICENSE) covers this project. The compiler, layout, drivers,
song mappings and tests derive from [Pipe Dream at 088c998](https://github.com/john-sparwasser/pipe-dream/tree/088c99849dcce6050a2ffc79d4ff74adb7563f09).
The byte comparisons come from its black-box AddmusicK tests.

[Quasar at ed02c32](https://github.com/john-sparwasser/quasar/tree/ed02c322fe85524e843a13eea1719d3f459ffae9)
is a modified build of Asar by Alcaro and contributors. It remains a separate,
replaceable shared library under [LGPL v3 or later](https://github.com/john-sparwasser/quasar/blob/quasar/LICENSE).
The build uses a local checkout. No Quasar binary is tracked here.
