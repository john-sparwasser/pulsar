#include "internal.hpp"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <set>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#endif
namespace {
using namespace pulsar;
constexpr auto usage = R"(Pulsar 0.1
  pulsar --mml SONG [HEX_ADDRESS]        Print N-SPC bytes (default 238D)
  pulsar --sfx FILE                      Print effect bytes
  pulsar --spc SONG OUT.spc              Export one song
  pulsar -norom [SONG ...]               Export to SPCs/ from music/
  pulsar --check                         Compile Addmusic_list.txt
  pulsar --bench [RUNS]                  Time cold and cached compilation
  pulsar BASE.sfc OUTPUT.sfc             Insert into a copy of a LoROM
Use --project DIR to select the project folder. Output paths must be new.
)";
void write_new(const fs::path &path, const Bytes &data) {
#ifdef _WIN32
    // The legacy Windows CRT can silently ignore the "x" in fopen("wbx").
    int fd = _wopen(path.c_str(), _O_WRONLY | _O_BINARY | _O_CREAT | _O_EXCL, _S_IREAD | _S_IWRITE);
    auto *f = fd < 0 ? nullptr : _fdopen(fd, "wb");
    if (!f && fd >= 0) {
        _close(fd);
        fs::remove(path);
    }
#else
    auto *f = std::fopen(path.string().c_str(), "wbx");
#endif
    if (!f) fail("cannot create " + path.string() + " (output must be new)");
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (std::fclose(f) || !ok) {
        fs::remove(path);
        fail("write failed: " + path.string());
    }
}
void print_hex(const Bytes &bytes) {
    string s;
    s.reserve(bytes.size() * 2);
    const char *hex = "0123456789ABCDEF";
    for (auto byte : bytes) {
        s += hex[byte >> 4];
        s += hex[byte & 15];
    }
    std::cout << s << "\n";
}
int parse(string_view arg, int radix, int max, int min) {
    Reader r{arg};
    int n = r.number(max, min, radix);
    if (!r.end()) fail("invalid number");
    return n;
}
void report(const Build &build) {
    std::cout << build.songs.size() << " slots, " << build.compiled << " distinct songs compiled\n";
}
void bench(const Project &p, int runs) {
    using namespace std::chrono;
    Compiler compiler;
    auto start = steady_clock::now();
    auto cold = compiler.build(p);
    auto split = steady_clock::now();
    for (int i = 0; i < runs; ++i)
        compiler.build(p);
    auto stop = steady_clock::now();
    report(cold);
    std::cout << "First build " << duration<double, std::milli>(split - start).count()
              << " ms, unchanged mean " << duration<double, std::milli>(stop - split).count() / runs
              << " ms (" << runs << " runs)\n";
}
void export_spcs(Project &p, const vector<string> &args) {
    if (args.size() > 1) {
        p.tracks.clear();
        for (size_t i = 1; i < args.size(); ++i)
            p.tracks.push_back({int(i), false, args[i]});
    }
    if (p.tracks.empty()) fail("no songs to export");
    auto build = Compiler().build(p);
    map<fs::path, Bytes> files;
    for (auto &track : p.tracks) {
        auto name = resource("music", track.file).stem().string();
        auto out = p.root / "SPCs" / (name + ".spc");
        if (files.contains(out) || fs::exists(out)) fail("duplicate output " + out.string());
        files.emplace(
            out, spc(p, build.at(track.id), name, resource(p.root / "music", track.file).parent_path()));
    }
    fs::create_directories(p.root / "SPCs");
    for (auto &[path, data] : files)
        write_new(path, data);
    report(build);
}
void run(fs::path root, const vector<string> &args) {
    if (args.empty() || args[0] == "--help") {
        std::cout << usage;
        return;
    }
    auto &mode = args[0];
    size_t n = args.size();
    if (mode == "--mml" && (n == 2 || n == 3)) {
        auto song = compile(text(args[1]));
        print_hex(song.link(n == 3 ? parse(args[2], 16, 65535, 0) : 0x238d));
    } else if (mode == "--sfx" && n == 2)
        print_hex(compile_effect(text(args[1])));
    else if (mode == "--spc" && n == 3) {
        auto p = load(root);
        GroupSizes sizes;
        for (auto &[key, group] : p.groups)
            sizes[key] = group.size();
        auto song = compile(text(args[1]), sizes, p.group_files);
        const auto input = fs::absolute(args[1]);
        write_new(args[2], spc(p, song, input.stem().string(), input.parent_path()));
    } else if (mode == "-norom") {
        auto p = load(root);
        export_spcs(p, args);
    } else if ((mode == "--check" && n == 1) || (mode == "--bench" && n <= 2)) {
        auto p = load(root);
        if (p.tracks.empty()) fail("empty or missing Addmusic_list.txt");
        if (mode == "--check")
            report(Compiler().build(p));
        else
            bench(p, n == 2 ? parse(args[1], 10, 100000, 1) : 20);
    } else if (n == 2 && !mode.starts_with("-")) {
        auto rom = read(mode);
        Bytes header;
        if (rom.size() % 0x8000 == 512) {
            header.assign(rom.begin(), rom.begin() + 512);
            rom.erase(rom.begin(), rom.begin() + 512);
        }
        auto p = load(root, rom);
        auto build = Compiler().build(p);
        auto result = insert(p, build, std::move(rom));
        result.insert(result.begin(), header.begin(), header.end());
        write_new(args[1], result);
        report(build);
    } else
        fail(usage);
}
} // namespace
int main(int argc, char **argv) {
    try {
        fs::path root = ".";
        vector<string> args;
        for (int i = 1; i < argc; ++i) {
            string arg = argv[i];
            if (arg == "--project" && i + 1 < argc)
                root = argv[++i];
            else if (arg != "-noblock")
                args.push_back(arg);
        }
        run(root, args);
    } catch (const std::exception &e) {
        std::cerr << "pulsar: " << e.what() << "\n";
        return 1;
    }
}
