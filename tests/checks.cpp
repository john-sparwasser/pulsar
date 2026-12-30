#include "pulsar/music.hpp"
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
    for (auto invalid : {"#0 r4", "#amk 2\n#0 o0 r4", "#amk 2\n#0 [r4]0", "#amk 2\n#0 q3 r4",
                         "#amk 2\n#0 r=-5", "#amk 2\n#0 $F1 $10 $00 $00 r4", "#amk 2\n#0 (2)3 r4",
                         "#amk 2\n#0 [r4 [r8]2]2", "#amk 2\n#0 $FF r4", "#amk 2\n#0 t0 r4",
                         "#amk 2\n#0 @30 r4", "#amk 2\n#0 *2 r4", "#amk 2\n#0 \"X=X\" X",
                         "#amk 2\n#0 q00 r4", "#amk 2\n#0 $DE $12 r4", "#amk 2\n#if X == 1\n#0 r4"}) {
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
    auto loop = compile("#amk 2\n#0 [r4]2");
    if (loop.link(0x1000) == loop.link(0x2000)) ++errors;
    try {
        loop.link(65535);
        ++errors;
    } catch (const std::runtime_error &) {
    }
    return errors != 0;
}
