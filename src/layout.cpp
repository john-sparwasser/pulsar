#include "internal.hpp"
#include <cstdio>
namespace pulsar {
int Image::add(const Bytes &data, int skip) {
    int start = end;
    if (data.size() - skip > ram.size() - end) fail("data exceeds ARAM");
    std::copy(data.begin() + skip, data.end(), ram.begin() + end);
    end += data.size() - skip;
    return start;
}
namespace {
int sample(Image &img, const Bytes &data) {
    if (data.size() < 11 || (data.size() - 2) % 9) fail("invalid BRR length");
    if ((data[data.size() - 9] & 1) == 0) fail("BRR missing end block");
    if ((data[data.size() - 9] & 2) && (word(data, 0) >= int(data.size() - 2) || word(data, 0) % 9))
        fail("invalid BRR loop");
    auto [it, fresh] = img.samples.emplace(data, img.end);
    if (fresh) img.add(data, 2);
    return it->second;
}
void effects(Image &img, const Project &p) {
    if (p.instruments.empty()) return;
    put(img.ram, 0x3f5, img.add(p.instruments));
    int tables[2];
    for (int port = 0; port < 2; ++port) {
        auto &list = p.effects[port];
        int count = list.empty() ? 0 : list.rbegin()->first + 1;
        tables[port] = img.add(Bytes(count * 2));
        put(img.ram, 0x3f7 + port * 2, tables[port]);
        img.ram[0x3fb + port] = count;
    }
    map<Bytes, int> offsets;
    for (int port = 0; port < 2; ++port) {
        for (auto &[id, data] : p.effects[port]) {
            auto [it, fresh] = offsets.emplace(data, img.end);
            if (fresh) img.add(data);
            put(img.ram, tables[port] + 2 * id, it->second);
        }
    }
}
void visit_samples(const Project &p, const Song &song, const fs::path &source_dir, auto place) {
    for (auto &key : song.groups)
        if (!p.groups.contains(key))
            fail("missing sample group #" + key + " (supply a group file or base ROM)");
    for (auto &key : song.groups)
        for (auto &data : p.groups.at(key))
            place(data);
    for (auto &name : song.samples) {
        auto root = p.root / "samples";
        auto relative = name;
        std::replace(relative.begin(), relative.end(), '\\', '/');
        // A song can refer to a sibling of #path. Normalize before joining the
        // project root, then apply the same containment checks as other resources.
        auto local = song.path.empty() ? fs::path{} : resource({}, song.path);
        auto nested = (local / relative).lexically_normal().generic_string();
        auto path = resource(root, nested);
        bool sibling = relative.starts_with("../") || relative.find("/../") != string::npos;
        if (!fs::exists(path) && !sibling) path = resource(root, name);
        // Resolve each track separately. Equal MML in two directories can use different BRRs.
        if (!fs::exists(path) && !source_dir.empty()) {
            path = resource(source_dir, nested);
            if (!fs::exists(path) && !sibling) path = resource(source_dir, name);
        }
        place(read_sample(path));
    }
}

// A global song can start over any local image. Keep its samples and a page-aligned
// directory resident, sharing the page between songs with identical mappings.
int global_directory(Image &img, const Project &p, const Song &song, const fs::path &source_dir,
                     map<Bytes, int> &pages) {
    Bytes directory;
    visit_samples(p, song, source_dir, [&](const Bytes &data) {
        if (directory.size() >= 1024) fail("sample directory exceeds 256 entries");
        int start = sample(img, data);
        int loop = start + word(data, 0);
        emit(directory, {start, start >> 8, loop, loop >> 8});
    });
    if (auto it = pages.find(directory); it != pages.end()) return it->second;
    img.end = (img.end + 255) & ~255;
    if (img.end >= 65536) fail("no ARAM for global sample directory");
    int page = img.add(directory) >> 8;
    pages.emplace(std::move(directory), page);
    return page;
}
} // namespace
Image base_image(const Project &p, const Build &build) {
    Image img;
    img.add(engine().bytes);
    effects(img, p);
    int count = std::count_if(p.tracks.begin(), p.tracks.end(), [](auto &t) { return t.global; });
    map<Bytes, int> pages;
    int table = img.add(Bytes(1 + count * 6));
    put(img.ram, 0x3fd, table);
    img.ram[table++] = count;
    for (auto &t : p.tracks)
        if (t.global) {
            auto &song = build.at(t.id);
            img.ram[table] = t.id;
            put(img.ram, table + 1, img.end);
            put(img.ram, table + 3, img.end + song.instruments);
            img.add(song.link(img.end));
            img.echo = std::max(img.echo, song.echo);
            img.globals_echo_free &= song.echo_disabled;
            try {
                img.ram[table + 5] = global_directory(
                    img, p, song,
                    t.file.empty() ? fs::path{} : resource(p.root / "music", t.file).parent_path(), pages);
            } catch (const std::exception &e) {
                fail(t.file + ": " + e.what());
            }
            table += 6;
        }
    for (auto &data : p.resident)
        sample(img, data);
    img.dir = (img.end + 255) & ~255;
    if (img.dir >= 0xff00) fail("no ARAM left for local songs");
    img.end = img.dir;
    return img;
}
void Image::local(const Project &p, const Song &song, const fs::path &source_dir) {
    size_t count = song.samples.size();
    for (auto &key : song.groups) {
        if (!p.groups.contains(key))
            fail("missing sample group #" + key + " (supply a group file or base ROM)");
        count += p.groups.at(key).size();
    }
    if (count > 256) fail("sample directory exceeds 256 entries");
    add(Bytes(4 * count));
    put(ram, 0x3f0, end);
    put(ram, 0x3f2, end + song.instruments);
    ram[0x3f4] = dir >> 8;
    add(song.link(end));
    int entry = dir;
    auto place = [&](const Bytes &data) {
        int start = sample(*this, data);
        put(ram, entry, start);
        put(ram, entry + 2, start + word(data, 0));
        entry += 4;
    };
    visit_samples(p, song, source_dir, place);
    echo = std::max(echo, song.echo);
    // Global songs share this image and can start without another upload.
    int limit = echo ? 65536 - 2048 * echo : 0xff00;
    if (globals_echo_free && song.echo_disabled && !echo) limit = 65536;
    if (end > limit) fail("song and samples overlap the echo buffer");
}

Bytes spc(const Project &p, const Song &song, string title, const fs::path &source_dir) {
    Project single;
    single.instruments = p.instruments;
    single.effects[0] = p.effects[0];
    single.effects[1] = p.effects[1];
    auto img = base_image(single, {});
    img.local(p, song, source_dir);
    img.ram[0xf6] = 1;
    Bytes file(0x10200);
    auto field = [&](int at, size_t size, const string &s) {
        std::copy_n(s.begin(), std::min(size, s.size()), file.begin() + at);
    };
    field(0, 33, "SNES-SPC700 Sound File Data v0.30");
    file[0x21] = file[0x22] = file[0x23] = 26;
    file[0x24] = 30;
    put(file, 0x25, engine().start);
    file[0x2b] = 0xef;
    field(0x2e, 32, title);
    field(0x6e, 16, "Pulsar");
    field(0xac, 5, "10000");
    for (auto &[key, value] : song.tags) {
        if (key == "title") field(0x2e, 32, string(value).append(32, '\0'));
        if (key == "game") field(0x4e, 32, value);
        if (key == "author") field(0xb1, 32, value);
        if (key == "comment") field(0x7e, 32, value);
        if (key == "length" && value != "auto") {
            Reader r{value};
            int m = r.number(16);
            r.require(':');
            int seconds = 60 * m + r.number(59);
            if (!r.end() || seconds > 999) fail("invalid #length");
            field(0xa9, 3, std::to_string(seconds));
        }
    }
    std::copy(img.ram.begin(), img.ram.end(), file.begin() + 0x100);
    std::copy(img.ram.begin() + 0xffc0, img.ram.end(), file.begin() + 0x101c0);
    return file;
}
} // namespace pulsar
