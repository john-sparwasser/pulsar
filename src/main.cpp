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
constexpr auto usage = "Pulsar " PULSAR_VERSION R"(
  pulsar --version                       Print the release version
  pulsar --mml SONG [HEX_ADDRESS]        Print N-SPC bytes (default 238D)
  pulsar --sfx FILE                      Print effect bytes
  pulsar --spc SONG OUT.spc              Export one song
  pulsar -norom [SONG ...]               Export to SPCs/ from music/
  pulsar --check                         Compile the song list
  pulsar --bench [RUNS]                  Time cold and cached compilation
  pulsar BASE.sfc OUTPUT.sfc             Insert into a copy of a LoROM
  pulsar [--list FILE] --rom BASE.sfc [--output OUT]

Examples:
  pulsar --list list.txt --rom base.sfc
  pulsar --list config/list.txt --rom roms/base.sfc --output game.sfc

Options:
  --list FILE     Select a song list for ROM insertion, --check, --bench or -norom
  --rom FILE      Supply the base ROM for insertion or stock samples for export
  --output FILE   Name the new ROM (default for base.sfc: base.pulsar.sfc)
  --project DIR   Select the project folder for music/, samples and effects

Relative CLI paths start in the directory where you run Pulsar.
With --list, Pulsar checks that directory first, then the project's music/ folder.
Without --list, Pulsar reads Addmusic_list.txt and uses only music/ for songs.
Output files must be new. The default ROM output goes in the working directory.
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
        auto source = track_path(p, track);
        auto name = source.stem().string();
        auto out = p.root / "SPCs" / (name + ".spc");
        if (files.contains(out) || fs::exists(out)) fail("duplicate output " + out.string());
        files.emplace(out, spc(p, build.at(track.id), name, source.parent_path()));
    }
    fs::create_directories(p.root / "SPCs");
    for (auto &[path, data] : files)
        write_new(path, data);
    report(build);
}
struct Options {
    fs::path root, list, rom, output;
    vector<string> args;
};

Options parse_options(int argc, char **argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        auto path = [&](fs::path &dest) {
            if (!dest.empty()) fail("duplicate " + arg);
            if (i + 1 == argc || !*argv[i + 1] || argv[i + 1][0] == '-') fail(arg + " requires a path");
            dest = argv[++i];
        };
        if (arg == "--project")
            path(options.root);
        else if (arg == "--list")
            path(options.list);
        else if (arg == "--rom")
            path(options.rom);
        else if (arg == "--output")
            path(options.output);
        else if (arg != "-noblock")
            options.args.push_back(arg);
    }
    if (options.root.empty()) options.root = ".";
    return options;
}

// Positional insertion still requires an output. Only --rom opts into a generated name.
void resolve_rom_paths(Options &options) {
    auto next = options.args.begin();
    const auto end = options.args.end();
    if (options.rom.empty()) {
        if (next == end) fail("specify --rom FILE or a command such as --check");
        options.rom = *next++;
        if (next == end && options.output.empty()) fail("missing output ROM path");
    }
    if (next != end && options.output.empty()) options.output = *next++;
    if (next != end) fail("too many ROM paths");
    if (options.output.empty()) {
        options.output = options.rom.stem();
        options.output += ".pulsar";
        options.output += options.rom.has_extension() ? options.rom.extension() : fs::path(".sfc");
    }
}

void run(Options options) {
    const auto &args = options.args;
    const auto n = args.size();
    const string mode = n ? args.front() : "";
    if (mode == "--version" && n == 1) {
        std::cout << "Pulsar " PULSAR_VERSION "\n";
        return;
    }
    if (mode == "--help" || (!n && options.rom.empty() && options.list.empty() && options.output.empty())) {
        std::cout << usage;
        return;
    }
    if (mode == "--mml" || mode == "--sfx") {
        if (!options.list.empty() || !options.rom.empty() || !options.output.empty())
            fail(mode + " does not use --list, --rom or --output");
        if (mode == "--mml" && (n == 2 || n == 3))
            print_hex(compile(text(args[1])).link(n == 3 ? parse(args[2], 16, 65535, 0) : 0x238d));
        else if (mode == "--sfx" && n == 2)
            print_hex(compile_effect(text(args[1])));
        else
            fail(usage);
        return;
    }

    const bool inserting = !mode.starts_with("-");
    if (inserting) {
        resolve_rom_paths(options);
    } else {
        if (!options.output.empty()) fail("--output is only for ROM insertion");
        if (!options.list.empty() && (mode == "--spc" || (mode == "-norom" && n > 1)))
            fail("--list cannot be combined with individual song names");
        const bool valid = (mode == "--spc" && n == 3) || mode == "-norom" ||
                           (mode == "--check" && n == 1) || (mode == "--bench" && n <= 2);
        if (!valid) fail(usage);
    }

    Bytes rom, header;
    if (!options.rom.empty()) {
        rom = read(options.rom);
        if (rom.size() % 0x8000 == 512) {
            header.assign(rom.begin(), rom.begin() + 512);
            rom.erase(rom.begin(), rom.begin() + 512);
        }
        if (rom.empty()) fail("empty ROM: " + options.rom.string());
    }
    auto project = load(options.root, rom, options.list);
    if (inserting) {
        auto build = Compiler().build(project);
        auto result = insert(project, build, std::move(rom));
        result.insert(result.begin(), header.begin(), header.end());
        write_new(options.output, result);
        report(build);
        std::cout << "Wrote " << options.output.string() << "\n";
    } else if (mode == "--spc") {
        GroupSizes sizes;
        for (auto &[key, group] : project.groups)
            sizes[key] = group.size();
        auto song = compile(text(args[1]), sizes, project.group_files);
        const auto input = fs::absolute(args[1]);
        write_new(args[2], spc(project, song, input.stem().string(), input.parent_path()));
    } else if (mode == "-norom") {
        export_spcs(project, args);
    } else {
        if (project.tracks.empty()) fail("empty or missing Addmusic_list.txt");
        if (mode == "--check")
            report(Compiler().build(project));
        else
            bench(project, n == 2 ? parse(args[1], 10, 100000, 1) : 20);
    }
}
} // namespace
int main(int argc, char **argv) {
    try {
        run(parse_options(argc, argv));
    } catch (const std::exception &e) {
        std::cerr << "pulsar: " << e.what() << "\n";
        return 1;
    }
}
