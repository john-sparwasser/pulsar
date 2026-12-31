#include "pulsar/music.hpp"
#include <algorithm>
#include <iostream>
using namespace pulsar;
int main() {
    std::pair<std::string, std::string> cases[] = {
#include "golden.inc"
    };
    int errors = 0;
    for (auto &[input, want] : cases) {
        try {
            std::string got;
            for (auto b : compile(input).link(0x238d)) {
                auto hex = "0123456789ABCDEF";
                got += hex[b >> 4];
                got += hex[b & 15];
            }
            if (got != want) {
                ++errors;
                std::cerr << input << "\n" << want << "\n" << got << "\n";
            }
        } catch (std::exception &e) {
            ++errors;
            std::cerr << input << "\n" << e.what() << "\n";
        }
    }
    std::cout << std::size(cases) - errors << "/" << std::size(cases) << " vectors passed\n";
    for (auto invalid : {"#amk 3\n#0 r4",
                         "#amk 5\n#0 r4",
                         "#amk 4\n#0 $FA$FE$80 r4",
                         "#amk 4\n#0 $FA$FE$80$02 r4",
                         "#amk 4\n#0 $FB$82$04$02 r4",
                         "#amk 4\n#0 (!1,5) r4",
                         "#amk 4\n#0 (!1,1) r4",
                         "#amk 4\n#0 $FC$01$01$06$00 r4",
                         "#amk 2\n#option amk109hotpatch\n#0 r4",
                         "#amk 4\n#0 r4\n#option amk109hotpatch",
                         "#amk 4\n#option amk109hotpatchX\n#0 r4",
                         "#amk 4\n#0 $FA $7F $FF r4",
                         "#amk 4\n#0 t5,0 r4",
                         "#0 r4",
                         "#amk 2\n#0 o0 r4",
                         "#amk 2\n#0 [r4]0",
                         "#amk 2\n#0 q3 r4",
                         "#amk 2\n#0 r=-5",
                         "#amk 2\n#0 $F1 $10 $00 $00 r4",
                         "#amk 2\n#0 (2)3 r4",
                         "#amk 2\n#0 [r4 [r8]2]2",
                         "#amk 2\n#0 $FF r4",
                         "#amk 2\n#0 t0 r4",
                         "#amk 2\n#0 @30 r4",
                         "#amk 2\n#0 *2 r4",
                         "#amk 2\n#0 \"X=X\" X",
                         "#amk 2\n#0 q00 r4",
                         "#amk 2\n#0 $DE $12 r4",
                         "#amk 2\n#if X == 1\n#0 r4"}) {
        try {
            compile(invalid);
            std::cerr << "accepted " << invalid << "\n";
            ++errors;
        } catch (const std::runtime_error &) {
        }
    }
    if (compile("#amk 2\n#define P 1\n#0 #if P == 1 y12 #endif r4").bytes !=
        compile("#amk 2\n#0 y12 r4").bytes)
        ++errors;
    const std::string patched = "#amk 4\r\n#option AMK109HotPatch ; comment\r\n";
    auto dry = compile(patched + "#3 $F4$01c8");
    auto wet = compile(patched + "#3 $F1 $02 $20 $01 c8");
    auto has_setup = [](const Song &song, int reserve) {
        const Bytes setup{0xfa, 4, uint8_t(reserve), 0xfa, 6, 1, 0xfa, 0x7f, 1};
        return song.bytes.at(6) == 0 && song.bytes.at(12) == 22 && song.bytes.size() >= 22 + setup.size() &&
               std::equal(setup.begin(), setup.end(), song.bytes.begin() + 22);
    };
    if (!dry.echo_disabled || !has_setup(dry, 0x80) || wet.echo_disabled || wet.echo != 2 ||
        !has_setup(wet, 2)) {
        std::cerr << "Incorrect hotpatch or echo initialization\n";
        ++errors;
    }
    auto equivalent = [&](std::string a, std::string b) {
        if (compile("#amk 4\n" + a).bytes != compile("#amk 4\n" + b).bytes) {
            std::cerr << "Different bytecode: " << a << " and " << b << "\n";
            ++errors;
        }
    };
    equivalent("#0 $F4$01c8", "#0 $F4 $01 c8");
    equivalent("#0 l=15. R", "#0 r=22");
    equivalent("#0 l8. C", "#0 c=36");
    equivalent("#0 v8,80 w12,120 t16,40 r4", "#0 $E8$08$50 $E1$0C$78 $E3$10$28 r4");
    equivalent("#0 (!!0) (!!-1) (!!1) r4", "#0 $FC$00$00$00$00 $FC$00$00$08$00 $FC$00$00$07$00 r4");
    equivalent("#tempoimmunity\n#0 r4", "#option tempoimmunity\n#0 r4");
    equivalent("#halvetempo\n#halvetempo\n#0 r4", "#option dividetempo 4\n#0 r4");
    equivalent("#0 $FA$7F$01 r4", "#0 $FA $7F $01 r4");
    equivalent("#0 (!12,7) (!12,8) r4", "#0 (!!1) (!!-1) r4");
    equivalent(R"("channel 1    = #0" "delay = 04" channel 1 $F1 $delay $20 $01 r4)",
               "#0 $F1 $04 $20 $01 r4");
    equivalent(R"("dyn = \"VOL=40\"" dyn #0 vVOL r4)", "#0 v40 r4");
    equivalent("#define %X 2\n#if %X == 2\n#0 r4\n#endif", "#0 r4");
    equivalent("#0 y10,1,2 r4", "#0 $DB $8A r4");
    equivalent("#0 h-12 o6 > c4", "#0 o6 c4");
    if (compile("\"k = r4\" #0 k\n#amk 4").bytes != compile("#amk 4\n#0 r4").bytes) ++errors;
    equivalent("#0 h5 [c8]2", "#0 [h5 c8]2");
    // A legacy loop would carry -24 into the second block, outside the playable range.
    if (compile("#amk 2\n#0 [h-24 o4 c8]2 h-12 [o2 g8]2").bytes !=
        compile("#amk 2\n#0 [h-24 o4 c8]2 h-12 [h-12 o2 g8]2").bytes)
        ++errors;
    equivalent(R"(#samples { "pad.brr" } #instruments { "Pad.brr" $FF $E0 $00 $03 $00 } #0 r4)",
               R"(#samples { "pad.brr" } #instruments { "pad.brr" $FF $E0 $00 $03 $00 } #0 r4)");
    equivalent("#0 n5 r4", "#0 $F8$05 r4");
    equivalent("#0 c4 $DD $00 $04 o5 C r4", "#0 c4 $DD $00 $04 $B0 r4");
    equivalent("#0 $FD$FE r4", "#0 $FD $FE r4");
    if (compile("#0 L=12. R\n#amk = 4").bytes != compile("#amk 4\n#0 r=18").bytes) ++errors;
    if (compile("#amk 4\n#samples { #AMM }\n#0 R4").groups != std::vector<std::string>{"amm"}) ++errors;
    for (auto preset : {"$FA$7F$01", "$FA$FE$20", "$FA$FE$A0$01"}) {
        auto prefix = std::string("#amk 4\n#3 ") + preset;
        if (!compile(prefix + " r4").echo_disabled || compile(prefix + " $F1$00$00$00 r4").echo_disabled)
            ++errors;
    }
    auto loop = compile("#amk 2\n#0 [r4]2");
    if (loop.link(0x1000) == loop.link(0x2000)) ++errors;
    try {
        loop.link(65535);
        ++errors;
    } catch (const std::runtime_error &) {
    }
    return errors != 0;
}
