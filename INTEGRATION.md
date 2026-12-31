# Use Pulsar in your project

Download the [release archive](https://github.com/john-sparwasser/pulsar/releases/tag/v0.1.0-preview.1) for your platform.
Extract all files into one folder. Run these examples from that folder.

| If you need to | Use |
| --- | --- |
| Export a playable SPC or build a ROM from any language | [Command line](#command-line) |
| Compile text in an editor without starting a process | [C or C++](#c-or-c) or [.NET](#net) |
| Cache a project across edits or work with custom sample groups in memory | [C++ source build](#c-source-build) |

The examples use [one quarter rest](examples/music/silence.txt). They require no game files or external samples.

## Command line

On Windows, use `.\pulsar.exe` in place of `./pulsar`.

```sh
./pulsar --mml examples/music/silence.txt 238D
./pulsar --spc examples/music/silence.txt silence.spc
```

The first command prints 35 bytes as 70 hexadecimal digits.
The second creates a silent 66,048-byte SPC file.
Use an SPC player to play an exported song. The hexadecimal output contains only the linked song data.

### Call Pulsar from an application

Pass each argument separately. Use a new output path for each export.
Check the exit code before you read the output. Pulsar writes diagnostics to standard error.

This Python example reads the SPC into memory. The temporary folder is removed after each export.

```python
from pathlib import Path
import os
import subprocess
import tempfile

tool = Path("pulsar.exe" if os.name == "nt" else "pulsar").resolve()

def export_spc(project, song):
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "preview.spc"
        result = subprocess.run(
            [tool, "--project", project, "--spc", song, out],
            capture_output=True, text=True, timeout=30,
        )
        if result.returncode:
            raise RuntimeError(result.stderr.strip())
        return out.read_bytes()

assert len(export_spc(".", "examples/music/silence.txt")) == 66048
```

### Use an AddmusicK project

Keep the sample folders and names from the source project. For example, use this layout for a single local song.

```text
game/
  Addmusic_list.txt
  Addmusic_sample groups.txt
  music/
    level.txt
  samples/
    ...
```

Put the following lines in `game/Addmusic_list.txt`. The slot number is hexadecimal.

```text
Globals:
Locals:
0A level.txt
```

```sh
./pulsar --project game --check
./pulsar --project game --spc game/music/level.txt level.spc
./pulsar --project game base.sfc result.sfc
```

- `--project` selects the folder for manifests and resources. Explicit input and output paths start at the working directory.
- `--check` compiles the listed songs. Use `--spc` to check the samples and the echo buffer for one song.
- For SPC export, supply the sample groups the song uses. A song without a `#samples` block uses `#default`.
- For individual BRR files, Pulsar searches `samples/` first and then the song folder. It checks the `#path` subfolder first in each location.
- For ROM insertion, start each build with an original SMW LoROM with unmodified sound hooks. Pulsar reads stock samples and effects from it.
- Use the ROM build to check the combined memory use of global and local songs. See [ROM limits](README.md#cli).

### Use a custom song list

Set your application's working directory to the folder that contains `tracks/`, `configs/` and `roms/`.
Put these lines in `configs/list.txt`.

```text
Globals:
01 tracks/title.txt
Locals:
0A tracks/level.txt
```

```sh
./pulsar --list configs/list.txt --check
./pulsar --list configs/list.txt --rom roms/base.sfc --output game.sfc
```

Pulsar reads `tracks/title.txt` and `tracks/level.txt` from the working directory.
If a song is missing there, Pulsar checks the project's `music/` folder.
Use `--project DIR` to select another folder for sample groups, samples and effects.
The list, ROM and output arguments still use the working directory.

Omit `--output` with `--rom roms/base.sfc` to create `base.pulsar.sfc` in the working directory.
Pulsar preserves the base ROM and refuses to overwrite an existing file.

## C or C++

Install CMake 3.25 or later and a C++ compiler. On Windows, use the x64 MSVC toolchain.

```sh
cmake -S examples/native -B native-build
cmake --build native-build --config Release
ctest --test-dir native-build -C Release -V
```

The [example](examples/native/main.cpp) prints `35 bytes`.
Adapt its [CMake file](examples/native/CMakeLists.txt) to point at the extracted package.
Include [pulsar/api.h](include/pulsar/api.h) and link to `pulsar_native`. On Windows, link to `pulsar_native.lib`.

Pass a NUL-terminated UTF-8 string and a 16-bit ARAM address to `pulsar_compile`.
Supply your own byte and error buffers. Pass both sizes in bytes.
Read only the returned byte count. On `-1`, read the UTF-8 diagnostic from the error buffer.

## .NET

Use the .NET 10 SDK to run the [example](examples/dotnet/Program.cs).

```sh
dotnet run --project examples/dotnet -c Release
```

Expect `35 bytes`. Copy the [project file's ItemGroup](examples/dotnet/Example.csproj) into your project.
Adjust the paths to [Pulsar.cs](bindings/Pulsar.cs) and the native libraries.
Call `Pulsar.Music.Compile(source, 0x238D)`. Catch `InvalidDataException` to display compiler diagnostics.

Both bindings return linked song bytes for the specified ARAM address.
They assume 20 samples each for `default` and `optimized`, and 12 for `amm`.
Use the CLI for sample loading, SPC export and ROM insertion.

## C++ source build

For an editor that recompiles many tracks, build Pulsar and Quasar from [source](README.md#build).
Put both checkouts under `vendor/`. Add these lines after you define your application target.

```cmake
add_subdirectory(vendor/pulsar EXCLUDE_FROM_ALL)
target_link_libraries(my_editor PRIVATE music)
```

Use C++23. On MSVC, match Pulsar's static runtime library setting.
Keep one `pulsar::Compiler` per project. Call it from one thread at a time.
This function exports the local song from the example project.

```cpp
#include <pulsar/music.hpp>

pulsar::Bytes preview(pulsar::Compiler& compiler, const std::filesystem::path& root) {
    auto project = pulsar::load(root);
    auto build = compiler.build(project);
    return pulsar::spc(project, build.at(0x0A), "Level", root / "music");
}
```

Pass the song's parent folder as the last argument for song-relative samples.
Catch `std::exception` at the application boundary. Display `what()` on failure.
The [C++ interface](include/pulsar/music.hpp) can change between previews. Pin the source revision in your build.

## Package your application

Use libraries that match the application architecture. Keep the native libraries together in your application output folder.
On Linux and macOS, preserve the library filenames and configure the loader to search that folder.
If the loader fails, check for both `pulsar_native` and Quasar (named `asar`).

Include [Pulsar's license](LICENSE) and the Quasar notices in `licenses/quasar/` from the archive.
Keep Quasar replaceable and provide its [matching source](https://github.com/john-sparwasser/quasar/tree/ed02c322fe85524e843a13eea1719d3f459ffae9).
See [source and licensing](README.md#source-and-licensing).
