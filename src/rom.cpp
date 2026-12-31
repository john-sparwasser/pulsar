#include "internal.hpp"
#include <set>
#include <sstream>
namespace pulsar {
namespace {
void check_rom(const Bytes &rom) {
    if (rom.size() < 0x80000 || rom.size() > 0x400000 || rom.size() % 0x8000 ||
        (rom[0x7fd5] != 0x20 && rom[0x7fd5] != 0x30))
        fail("expected an unheadered SMW LoROM (512 KiB to 4 MiB)");
    auto hook = [&](int at, int a, int b, int c) {
        if (rom[at] != a || rom[at + 1] != b || rom[at + 2] != c)
            fail("unrecognized sound hooks: start with an unpatched base ROM");
    };
    hook(0xe8, 0xa9, 0, 0x8d);
    hook(0xfd, 0xa9, 0, 0x8d);
    hook(0x10e, 0xa9, 0xb1, 0x8d);
    hook(0x148, 0xa9, 0xd6, 0x8d);
    hook(0x159, 0xa9, 0, 0x8d);
    hook(0x179, 0xad, 0xfb, 0x1d);
}
Bytes upload(const Bytes &rom, size_t at) {
    Bytes ram(65536);
    while (at + 4 <= rom.size()) {
        int n = word(rom, at), dest = word(rom, at + 2);
        if (!n) return ram;
        at += 4;
        if (at + n > rom.size() || dest + n > 65536) fail("invalid SPC upload");
        std::copy_n(rom.begin() + at, n, ram.begin() + dest);
        at += n;
    }
    fail("unterminated SPC upload");
}
void stock_effects(Project &p, const Bytes &aram) {
    p.instruments.assign(aram.begin() + 0x5570, aram.begin() + 0x561b);
    std::set<int> starts{0x5fdb};
    int tables[] = {0x5681, 0x5619}, counts[] = {42, 44};
    for (int port = 0; port < 2; ++port)
        for (int i = 1; i <= counts[port]; ++i) {
            int start = word(aram, tables[port] + 2 * i);
            if (start >= 0x561b && start < 0x5fdb) starts.insert(start);
        }
    for (int port = 0; port < 2; ++port)
        for (int i = 1; i <= counts[port]; ++i) {
            int start = word(aram, tables[port] + 2 * i);
            if (start >= 0x561b && start < 0x5fdb)
                p.effects[port][i] = Bytes(aram.begin() + start, aram.begin() + *starts.upper_bound(start));
        }
}
struct SongSite {
    int snes, original, slot;
};
constexpr SongSite sites[] = {
#include "sites.inc"
};
void renumber(Bytes &rom) {
    for (auto [snes, original, slot] : sites) {
        int at = ((snes >> 16) * 0x8000) + (snes & 0x7fff);
        if (rom.at(at) == original) rom[at] = slot;
    }
}
struct Patch {
    std::ostringstream source;
    map<string, Bytes> files;
    map<Bytes, string> blocks;
    int remaining = 0;

    // Quasar limits the number of freespace allocations per patch. Pack labels and
    // binaries together without crossing a LoROM bank or its eight-byte RATS tag.
    void reserve(int size) {
        if (size > remaining) {
            source << "freedata\n";
            remaining = 0x8000 - 8;
        }
        remaining -= size;
    }
    void list(const Image &img, string label, bool boot) {
        vector<string> names;
        auto block = [&](int start, int size) {
            Bytes data;
            emit(data, {size, size >> 8, start, start >> 8});
            data.insert(data.end(), img.ram.begin() + start, img.ram.begin() + start + size);
            auto [it, fresh] = blocks.try_emplace(std::move(data));
            if (fresh) {
                it->second = label + "_block" + std::to_string(names.size());
                reserve(it->first.size());
                source << it->second << ":\n incbin \"" << it->second << ".bin\"\n";
                files.emplace(it->second + ".bin", it->first);
            }
            names.push_back(it->second);
        };
        // Each upload must fit inside a LoROM bank, including its RATS tag.
        for (int at = boot ? 0x400 : img.dir; at < img.end; at += 0x7000)
            block(at, std::min(0x7000, img.end - at));
        block(0x3f0, boot ? 16 : 5);
        reserve(1 + 3 * (names.size() + 1) + 4);
        source << label << ":\n db " << names.size() + 1 << "\n";
        for (auto &name : names)
            source << " dl " << name << "\n";
        source << " dl " << label << "_jump\n" << label << "_jump:\n dw $0000, $0400\n";
    }
};
} // namespace
void load_stock(Project &p, const Bytes &rom) {
    check_rom(rom);
    stock_effects(p, upload(rom, 0x70000));
    auto ram = upload(rom, 0x78000);
    auto &group = p.groups["default"];
    for (int i = 0; i < 20; ++i) {
        int start = word(ram, 0x8000 + i * 4), loop = word(ram, 0x8002 + i * 4);
        int end = start;
        if (start < 0x8100) fail("invalid stock sample address");
        do {
            if (end + 9 > 65536) fail("unterminated stock sample");
            end += 9;
        } while (!(ram[end - 9] & 1));
        Bytes data(2);
        put(data, 0, (loop - start) & 0xffff);
        data.insert(data.end(), ram.begin() + start, ram.begin() + end);
        group.push_back(data);
    }
    p.groups["optimized"] = group;
}
Bytes insert(const Project &p, const Build &build, Bytes rom) {
    check_rom(rom);
    if (p.tracks.empty()) fail("empty Addmusic_list.txt");
    auto base = base_image(p, build);
    Patch plan;
    auto boot = base;
    // No song runs at boot. Only resident global songs can request echo here.
    Song startup;
    startup.groups = {"default"};
    startup.echo_disabled = true;
    boot.local(p, startup);
    put(boot.ram, 0x3f0, 0);
    plan.list(boot, "BootList", true);
    std::array<bool, 256> global{};
    std::array<string, 256> entries;
    entries.fill("$000000");
    for (auto &t : p.tracks) {
        if (t.global) {
            global.at(t.id) = true;
            continue;
        }
        auto local = base;
        try {
            local.local(p, build.at(t.id), resource(p.root / "music", t.file).parent_path());
        } catch (const std::exception &e) {
            fail(t.file + ": " + e.what());
        }
        entries.at(t.id) = "Song" + std::to_string(t.id);
        plan.list(local, entries.at(t.id), false);
    }
    plan.source << "freedata\nSongLists:\n";
    for (auto &name : entries)
        plan.source << " dl " << name << "\n";
    plan.source << "Global:\n";
    for (bool flag : global)
        plan.source << " db " << flag << "\n";
    renumber(rom);
    if (rom.size() == 0x80000) {
        rom.resize(0x100000);
        rom[0x7fd7] = 10;
    }
    patch(rom, plan.source.str(), plan.files);
    return rom;
}
} // namespace pulsar
