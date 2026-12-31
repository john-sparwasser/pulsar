#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace pulsar {
using Bytes = std::vector<uint8_t>;
using GroupFiles = std::map<std::string, std::vector<std::string>>;
using GroupSizes = std::map<std::string, int>;

// Addresses are offsets until linked. The same song can move when the resident set changes.
struct Song {
    Bytes bytes;
    std::vector<int> relocations;
    int instruments = 0, echo = 0;
    std::vector<std::string> groups, samples;
    std::string path;
    std::map<std::string, std::string> tags;
    bool echo_disabled = false;
    Bytes link(int address) const;
};
Song compile(std::string_view source,
             const GroupSizes &sizes = {{"default", 20}, {"optimized", 20}, {"amm", 12}});
Song compile(std::string_view source, const GroupSizes &sizes, const GroupFiles &files);
Bytes compile_effect(std::string_view source, bool no_end = false);

struct Track {
    int id;
    bool global;
    std::string file;
    std::filesystem::path source_root; // Empty for the usual project music/ directory.
};
struct Project {
    std::filesystem::path root;
    std::vector<Track> tracks;
    std::map<std::string, std::vector<Bytes>> groups;
    std::vector<Bytes> resident;
    Bytes instruments;
    std::map<int, Bytes> effects[2];
    GroupFiles group_files;
};
Project load(const std::filesystem::path &root, const Bytes &rom = {},
             const std::filesystem::path &list = {});
using Compiled = std::shared_ptr<const Song>;
struct Build {
    std::map<int, Compiled> songs;
    const Song &at(int id) const { return *songs.at(id); }
    size_t compiled = 0;
};
class Compiler {
    GroupSizes sizes;
    GroupFiles files;
    std::map<std::string, Compiled> cache;

  public:
    Build build(const Project &project);
};
Bytes spc(const Project &project, const Song &song, std::string title,
          const std::filesystem::path &source_dir = {});
Bytes insert(const Project &project, const Build &build, Bytes rom);
} // namespace pulsar
