#include "pulsar/music.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace pulsar;
namespace fs = std::filesystem;
using namespace std::chrono;

struct Fixture {
    fs::path root;
    Fixture()
        : root(fs::temp_directory_path() /
               ("pulsar-bench-" + std::to_string(steady_clock::now().time_since_epoch().count()))) {
        if (!fs::create_directory(root)) throw std::runtime_error("fixture collision");
        fs::create_directory(root / "music");
    }
    ~Fixture() {
        std::error_code e;
        fs::remove_all(root, e);
    }
};
int main() {
    Fixture fixture;
    Project project;
    project.root = fixture.root;
    std::string body;
    for (int i = 0; i < 512; ++i)
        body += "v100 [r8 r16]2 q7f r4 ";
    for (int i = 1; i <= 128; ++i) {
        project.tracks.push_back({i, false, std::to_string(i) + ".txt"});
        std::ofstream(project.root / "music" / project.tracks.back().file)
            << "#amk 2\n#0 v" << i << " " << body;
    }
    Compiler compiler;
    auto measure = [&](const char *name, int expected) {
        auto start = steady_clock::now();
        auto build = compiler.build(project);
        auto ms = duration<double, std::milli>(steady_clock::now() - start).count();
        if (build.compiled != size_t(expected) || build.songs.size() != 128)
            throw std::runtime_error("invalid cache count");
        std::cout << name << " " << ms << " ms (" << build.compiled << " compiled)\n";
        return build.at(1).link(0x238d);
    };
    auto first = measure("cold", 128);
    if (first != measure("unchanged", 0)) return 1;
    std::ofstream(project.root / "music/1.txt") << "#amk 2\n#0 v200 " << body;
    if (first == measure("edit", 1)) return 1;
    project.groups["default"].resize(2);
    measure("group size changed", 128);
    project.group_files["default"] = {"a.brr", "b.brr"};
    measure("group filenames added", 128);
    project.group_files["default"] = {"b.brr", "a.brr"};
    measure("group order changed", 128);
}
