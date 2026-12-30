# SPC export with stock Asar 1.91

On Apple Silicon, amk-next exported the 13-track batch in 46.93 ms.
The local macOS build of AddmusicK 1.0.5 took 480.49 ms.
Both loaded the same Asar 1.91 library. These times include process startup,
compilation, driver assembly and SPC output. They exclude ROM insertion.

| Sound effect lists | Input | AddmusicK | amk-next | Speedup |
| --- | --- | ---: | ---: | ---: |
| Original | cal.mml (46 compiled bytes) | 137.55 ms | 32.16 ms | 4.28× |
| Original | dv.mml (33,611 compiled bytes) | 224.91 ms | 30.71 ms | 7.32× |
| Original | All 13 | 480.49 ms | 46.93 ms | 10.24× |
| Empty | cal.mml | 72.77 ms | 25.71 ms | 2.83× |
| Empty | dv.mml | 162.64 ms | 29.66 ms | 5.48× |
| Empty | All 13 | 418.60 ms | 47.38 ms | 8.83× |

AddmusicK processes the project's effects and global song during SPC export.
amk-next exports the requested songs independently. Emptying both effect lists
removes the effect work. The global song remains in AddmusicK's build.
These results measure both CLI workflows. They do not isolate compiler or assembler speed.

## Method

- Each entry is the median of 21 fresh processes after two warm-ups. The tools
  alternate starting order. Each call uses `-norom -noblock` and the same input names.
  The amk-next in-memory cache starts empty. The benchmark removes previous SPC
  outputs before starting the timer.
- The harness checks dynamic loader traces in untimed runs. Both programs used the
  same file from Asar v1.91 (`6a6dbda`, SHA-256
  `1e03c1cb378ce555f331634d310acd6925f63e8fab67fdfbf2522202a096f908`).
- Both arm64 builds used Apple Clang 21 and `-O3`. amk-next was at `0868c65`.
  The baseline was HertzDevil/AddmusicK at `c6f8f46` with the local macOS changes
  to `Core.h`, `Track.h` and `globals.cpp`. The upstream checkout failed to
  build directly. A build with only a syntax fix produced incorrect sample indices,
  so it was excluded. The official Windows executable was not tested.
- All 116,348 bytes of the 13 compiled songs matched in both configurations.
  The harness verifies each song in its amk-next SPC and links it at the corresponding
  AddmusicK address for comparison. The drivers, sample layouts and complete SPC
  files differ. This test does not establish equivalent playback.

## Repeat the comparison

The [macOS benchmark](tools/compare_asar.py) needs Pipe Dream's local AddmusicK test
folder, including the 13 MML files, test.mml, manifests, driver and samples.
Use `--stock PATH` to select an optimized AddmusicK executable. The default is the
folder's existing `addmusick`. The harness uses temporary copies of the project.

```sh
python3 tools/compare_asar.py ../romhacking/AddmusicK/test \
  ../romhacking/asar/build/asar/lib/libasar.dylib build/amk-next
```

## ROM insertion

Neither tool completed the full 13-track project on a copy of Pipe Dream's base ROM.

- AddmusicK rejected a request larger than its `0x7FF8` free-space limit.
  With one local song and only the default sample group, Asar reported
  `Emisplaced_else` in AddmusicK's generated SNES patch.
- amk-next rejected the zero-length `EMPTY.brr` placeholder in the AMM group.
  Removing that group exposed an ARAM overflow on `ct_fanfare_2.opt.mml`.
  A build with one local song and only the default group succeeded.
  In-game playback remains unverified.
