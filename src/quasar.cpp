#include "drivers.hpp"
#include "internal.hpp"
#include <asar.h>
#include <mutex>
extern "C" bool asar_init();
namespace pulsar {
namespace {
// Quasar owns process-wide label and error tables. Consume them before releasing the lock.
std::mutex gate;
void assemble(Bytes &rom, const string &source, const map<string, Bytes> &files, bool checksum) {
    static const bool ready = [] {
        int api = asar_apiversion();
        return api >= 303 && api < 400 && asar_init();
    }();
    if (!ready) fail("requires Quasar with Asar API 3.03 or compatible");
    const string root = (fs::current_path() / "pulsar-memory").generic_string() + "/";
    string entry = root + "main.asm";
    vector<string> names;
    names.reserve(files.size());
    vector<memoryfile> memory{{entry.c_str(), source.data(), source.size()}};
    for (auto &[name, data] : files) {
        names.push_back(root + name);
        memory.push_back({names.back().c_str(), data.data(), data.size()});
    }
    int length = rom.size();
    if (checksum) rom.resize(0x400000);
    patchparams p{};
    p.structsize = sizeof(p);
    p.patchloc = entry.c_str();
    p.romdata = reinterpret_cast<char *>(rom.data());
    p.buflen = rom.size();
    p.romlen = &length;
    p.should_reset = true;
    p.memory_files = memory.data();
    p.memory_file_count = memory.size();
    p.override_checksum_gen = true;
    p.generate_checksum = checksum;
    if (!asar_patch_ex(&p)) {
        string message = "Quasar assembly failed";
        int count = 0;
        auto errors = asar_geterrors(&count);
        for (int i = 0; i < count; ++i)
            message += "\n" + string(errors[i].fullerrdata);
        fail(message);
    }
    rom.resize(length);
}
} // namespace
const Engine &engine() {
    static const Engine result = [] {
        std::lock_guard lock(gate);
        Bytes rom(0x80000);
        assemble(rom, engine_source(), {}, false);
        int start = asar_getlabelval("Start"), end = asar_getlabelval("EngineEnd");
        if (start < 0x400 || end <= start || end > 65536 || end - 0x400 > int(rom.size()))
            fail("invalid engine labels");
        rom.resize(end - 0x400);
        return Engine{std::move(rom), start};
    }();
    return result;
}
void patch(Bytes &rom, string source, const map<string, Bytes> &files) {
    std::lock_guard lock(gate);
    assemble(rom, string("!HighSong = 0\n") + hooks_source + "\n" + source, files, true);
}
} // namespace pulsar
