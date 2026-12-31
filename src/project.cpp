#include "internal.hpp"
#include <atomic>
#include <exception>
#include <fstream>
#include <set>
#include <sstream>
#include <thread>
namespace pulsar {
template <class Buffer> static Buffer read_file(const fs::path &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    auto n = in.tellg();
    if (n < 0 || n > 16 * 1024 * 1024) fail("cannot read file or file too large: " + path.string());
    Buffer data;
    data.resize(static_cast<size_t>(n));
    if (!in.seekg(0).read(reinterpret_cast<char *>(data.data()), n)) fail("read failed: " + path.string());
    return data;
}
Bytes read(const fs::path &path) {
    return read_file<Bytes>(path);
}
Bytes read_sample(const fs::path &file) {
    auto data = read(file);
    // AMK uses an empty EMPTY.brr to reserve an index in a sample group.
    if (data.empty() && lowercase(file.filename().string()) == "empty.brr") {
        data.resize(11);
        data[2] = 1; // one silent, non-looping end block after the loop offset
    }
    return data;
}
string text(const fs::path &path) {
    auto s = read_file<string>(path);
    if (s.starts_with("\xef\xbb\xbf")) s.erase(0, 3);
    return s;
}
fs::path resource(const fs::path &root, string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    fs::path file(name);
    if (name.empty() || file.has_root_path() || name.find(':') != string::npos ||
        name.find('\0') != string::npos)
        fail("invalid resource path: " + name);
    for (const auto &part : file)
        if (part == "..") fail("invalid resource path: " + name);
    return root / file;
}

fs::path track_path(const Project &project, const Track &track) {
    return resource(track.source_root.empty() ? project.root / "music" : track.source_root, track.file);
}

namespace {
void load_groups(Project &p) {
    auto file = p.root / "Addmusic_sample groups.txt";
    if (!fs::exists(file)) return;
    auto src = text(file);
    Reader r{src};
    auto skip = [&] {
        r.skip();
        while (r.take(';')) {
            while (!r.end() && r.peek() != '\n')
                r.next();
            r.skip();
        }
    };
    skip();
    while (!r.end()) {
        r.require('#');
        auto name = r.name(true);
        skip();
        r.require('{');
        skip();
        auto &group = p.groups[name];
        group.clear();
        auto &files = p.group_files[name];
        files.clear();
        while (!r.take('}')) {
            auto path = r.quoted();
            if (group.size() >= 256) r.error("too many samples");
            auto file = resource(p.root / "samples", path);
            auto data = read_sample(file);
            files.push_back(path);
            group.push_back(data);
            skip();
            if (r.take('!')) p.resident.push_back(std::move(data));
            skip();
        }
        skip();
    }
}
void load_list(Project &p, bool effects, const fs::path &list = {}) {
    auto file =
        list.empty() ? p.root / (effects ? "Addmusic_sound effects.txt" : "Addmusic_list.txt") : list;
    if (list.empty() && !fs::exists(file)) return;
    const auto caller = list.empty() ? fs::path{} : fs::current_path();
    std::istringstream lines(text(file));
    int section = -1;
    std::set<int> seen;
    map<string, Bytes> by_file;
    map<int, string> aliases;
    for (string line; std::getline(lines, line);) {
        line = line.substr(0, line.find(';'));
        line.resize(line.find_last_not_of(" \t\r") + 1);
        Reader r{line};
        r.skip();
        if (r.end()) continue;
        auto key = lowercase(line.substr(r.pos));
        if (key == (effects ? "sfx1df9:" : "globals:")) {
            section = 0;
            continue;
        }
        if (key == (effects ? "sfx1dfc:" : "locals:")) {
            section = 1;
            continue;
        }
        if (section < 0) fail("missing section in " + file.string());
        int id = r.number(effects ? 127 : 254, 1, 16);
        if (!std::isspace((unsigned char)r.peek())) fail("missing slot name: " + line);
        if (!seen.insert(id + (effects ? 256 * section : 0)).second) fail("duplicate slot: " + line);
        r.skip();
        bool alias = effects && r.take('*'), no_end = effects && r.take('?');
        r.skip();
        auto name = line.substr(r.pos);
        if (!effects) {
            Track track{id, section == 0, name};
            // Select once so compilation and BRR lookup always use the same directory.
            if (!list.empty()) {
                auto direct = resource(caller, name);
                if (fs::exists(direct) || !fs::exists(track_path(p, track))) track.source_root = caller;
            }
            p.tracks.push_back(std::move(track));
            continue;
        }
        string path = (section ? "1DFC/" : "1DF9/") + name;
        if (alias)
            aliases[id + section * 256] = path;
        else {
            auto src = text(resource(p.root, path));
            try {
                p.effects[section][id] = by_file[path] = compile_effect(src, no_end);
            } catch (const std::exception &e) {
                fail(path + ": " + e.what());
            }
        }
    }
    for (auto &[key, path] : aliases) {
        if (!by_file.contains(path)) fail("missing effect alias target " + path);
        p.effects[key / 256][key % 256] = by_file.at(path);
    }
}
} // namespace
Project load(const fs::path &root, const Bytes &rom, const fs::path &list) {
    Project p;
    p.root = root;
    if (!rom.empty()) load_stock(p, rom);
    load_groups(p);
    load_list(p, false, list);
    if (!list.empty() && p.tracks.empty()) fail("empty song list: " + list.string());
    if (!rom.empty() && !fs::exists(root / "Addmusic_sample groups.txt"))
        p.resident = p.groups.at("default");
    if (!rom.empty()) load_list(p, true);
    return p;
}

Build Compiler::build(const Project &project) {
    GroupSizes current;
    for (auto &[name, group] : project.groups)
        current[name] = group.size();
    if (current != sizes || files != project.group_files) {
        cache.clear();
        sizes = std::move(current);
        files = project.group_files;
    }
    // Deduplicate before starting workers. Only the main thread mutates the cache.
    map<string, Compiled> next;
    struct Job {
        const string *source;
        Compiled *output;
        string path;
        std::exception_ptr error;
    };
    vector<Job> jobs;
    map<int, Compiled *> slots;
    for (auto &track : project.tracks) {
        auto [it, added] = next.try_emplace(text(track_path(project, track)));
        if (added) {
            if (auto hit = cache.find(it->first); hit != cache.end())
                it->second = hit->second;
            else
                jobs.push_back({&it->first, &it->second, track.file, {}});
        }
        slots[track.id] = &it->second;
    }
    std::atomic_size_t index = 0;
    auto work = [&] {
        for (size_t i; (i = index++) < jobs.size();) {
            auto &job = jobs[i];
            try {
                *job.output = std::make_shared<Song>(compile(*job.source, sizes, files));
            } catch (...) {
                job.error = std::current_exception();
            }
        }
    };
    {
        vector<std::jthread> threads;
        size_t count = std::min<size_t>(jobs.size(), std::thread::hardware_concurrency());
        for (size_t i = 1; i < count; ++i)
            threads.emplace_back(work);
        work();
    }
    for (auto &job : jobs)
        if (job.error) {
            try {
                std::rethrow_exception(job.error);
            } catch (const std::exception &e) {
                fail(job.path + ": " + e.what());
            }
        }
    Build result;
    result.compiled = jobs.size();
    for (auto &[id, song] : slots)
        result.songs.emplace(id, *song);
    cache = std::move(next);
    return result;
}
} // namespace pulsar
