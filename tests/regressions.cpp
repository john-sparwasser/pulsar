#include "internal.hpp"
#include <algorithm>
#include <iostream>

using namespace pulsar;

int main() {
    int errors = 0;
    auto check = [&](bool ok, const char *message) {
        if (!ok) {
            std::cerr << message << "\n";
            ++errors;
        }
    };
    auto effect = [&](const char *source, Bytes expected) {
        try {
            check(compile_effect(source) == expected, source);
        } catch (const std::exception &e) {
            std::cerr << source << ": " << e.what() << "\n";
            ++errors;
        }
    };
    // SMW effects use a duration, optional stereo volumes and an absolute pitch.
    effect("o2 v20 c4", {48, 20, 0x8c, 0});
    effect("o5 v100 c4", {48, 100, 0xb0, 0});
    effect("v20,40 > c8 < h-1 c8", {24, 20, 40, 0xb0, 24, 0xa3, 0});
    effect("@0,1F c8", {0xda, 0x9f, 0, 24, 0xa4, 0});
    effect("c=0 r4", {48, 0xc7, 0});
    for (auto bad : {"q7f c8", "c8 & d8", "v128 c8", "o1 c-4", "@1,20 r4"}) {
        try {
            compile_effect(bad);
            check(false, bad);
        } catch (const std::runtime_error &) {
        }
    }

    const string patched = "#amk 4\n#option amk109hotpatch\n#0 ";
    const auto dry = compile(patched + "$FA $04 $80 r4");
    check(dry.echo_disabled && dry.bytes.at(24) == 0x80, "explicit no-echo must not reserve a buffer");
    check(!compile(patched + "$FA $04 $80 $F1 $00 $20 $01 r4").echo_disabled, "zero delay still writes");
    check(compile(patched + "$F6 $7D $03 r4").echo == 3, "raw EDL must reserve memory");
    check(compile(patched + "c4^4 $DD $00 $30 $A6").bytes ==
              compile(patched + "c4^4$DD $00 $30 $A6").bytes,
          "space before a tied bend changed its timing");

    check(compile("#amk 4\n#0 c4 $DD $00 $0C d4 e4").bytes == compile("#amk 4\n#0 c4 $DD $00 $0C d e4").bytes,
          "a length after a bend target must be ignored");
    check(compile("#amk 4\n#0 c4 \xc2\xb4 d4").bytes == compile("#amk 4\n#0 c4 d4").bytes,
          "a stray accent must be ignored");
    check(compile("#amk 2\n#6 @21 c4 d4 [e4]2 @0 c4").bytes == compile("#amk 2\n#6 @21 c4 @21 d4 [@21 e4]2 @0 c4").bytes,
          "channel 6 must repeat a drum until the next instrument");
    check(compile("#amk 2\n#5 @21 c4 d4").bytes != compile("#amk 2\n#5 @21 c4 @21 d4").bytes,
          "other channels must play a drum once");
    check(compile("#amk 4\nl16\n#1 c d\n#0 e").bytes == compile("#amk 4\n#1 l16 c d\n#0 l16 e").bytes,
          "a default length before the first channel must reach every channel");
    check(compile("#amk 2\n#0 l4 o5 c >\n#1 d").bytes == compile("#amk 2\n#0 l4 o5 c >\n#1 l4 o6 d").bytes,
          "octave and default length must continue in the next channel");
    check(compile("#am4\n#0 l4 o5 c\n#1 d").bytes == compile("#am4\n#0 l4 o5 c\n#1 l8 o4 d").bytes,
          "octave and default length must not continue in an older song");
    check(compile("#am4\n#0 h2 [c4]2 d4").bytes == compile("#am4\n#0 [c4]2 h2 d4").bytes,
          "loops in an older song must keep their own transposition");
    auto ends_with = [](const Bytes &all, const Bytes &tail) {
        return all.size() >= tail.size() && std::equal(tail.rbegin(), tail.rend(), all.rbegin());
    };
    auto has = [](const Bytes &bytes, Bytes part) {
        return std::search(bytes.begin(), bytes.end(), part.begin(), part.end()) != bytes.end();
    };
    check(ends_with(compile("#amk 1\n#0 $FC $08 $B3 c4").bytes, {0xf4, 9, 0, 0xfa, 1, 0xb3, 0}),
          "#amk 1 gain must become remote code");
    // The loop's body keeps the place its call names, before the remote code found inside it.
    check(ends_with(compile("#amk 1\n#0 $FC $08 $B3 $FA $05 $A8 c4").bytes, {0xfa, 1, 0xb3, 0, 0xfa, 1, 0xa8, 0}) &&
              has(compile("#amk 1\n#0 $FC $08 $B3 $FA $05 $A8 c4").bytes, {3, 0, 0x30, 0x7f, 0xa4}) &&
              has(compile("#amk 1\n#0 $FA $05 $A8 $FC $08 $B3 c4").bytes, {3, 0, 0x30, 0x7f, 0xa4}) &&
              ends_with(compile("#amk 1\n#0 $FA $05 $A8 $FC $08 $B3 c4").bytes, {0xfa, 1, 0xa8, 0, 0xfa, 1, 0xb3, 0}) &&
              has(compile("#amk 1\n#0 $FA $05 $A8 $FC $00 $00 c4").bytes, {3, 0, 0x30, 0x7f, 0xa4}) &&
              ends_with(compile("#amk 1\n#0 $FA $05 $A8 $FC $00 $00 c4").bytes, {0xfa, 1, 0xa8, 0, 0xfa, 1, 0, 0}) &&
              has(compile("#amk 1\n#0 $FC $08 $B3 $FA $05 $A8 $FA $05 $00 c4").bytes, {0xfc, 0, 0, 0, 0, 0x30, 0x7f, 0xa4}),
          "#amk 1's two gains at once must come at the release");
    check(ends_with(compile("#amk 1\n#0 [$FC $08 $B3 c4]2").bytes, {0xf4, 9, 0, 0xfa, 1, 0xb3, 0}),
          "a loop with #amk 1 gain must play its own notes");

    // Exactly 64 KiB fits only if every song that shares the image leaves echo off.
    Project p;
    p.groups["default"] = {};
    Song full = compile(patched + "r4");
    Image image;
    image.end = image.dir = 0xfe00;
    full.bytes.resize(512);
    auto shared = image;
    image.local(p, full);
    check(image.end == 65536, "dry image lost its last page");
    shared.globals_echo_free = false;
    try {
        shared.local(p, full);
        check(false, "global echo can overwrite local data");
    } catch (const std::runtime_error &e) {
        check(string(e.what()).find("echo buffer") != string::npos, "unexpected layout failure");
    }
    return errors != 0;
}
