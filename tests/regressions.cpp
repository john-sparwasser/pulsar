#include "internal.hpp"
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
