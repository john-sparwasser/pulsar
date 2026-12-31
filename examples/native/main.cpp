#include <pulsar/api.h>
#include <cstdio>

int main() {
    constexpr char source[] = "#amk 4\n#option amk109hotpatch\n#samples { }\n#0 r4";
    unsigned char bytes[65536];
    char error[1024] = {};
    int size = pulsar_compile(source, 0x238D, bytes, sizeof bytes, error, sizeof error);
    if (size < 0) {
        std::fprintf(stderr, "%s\n", error);
        return 1;
    }
    std::printf("%d bytes\n", size);
    return size == 35 ? 0 : 1;
}
