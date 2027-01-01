#include "internal.hpp"
#include <algorithm>
#include <gme/gme.h>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace pulsar;

// At 32 kHz stereo, each millisecond spans 64 interleaved samples.
std::vector<short> render(const pulsar::Bytes &file, int end_ms) {
    Music_Emu *emu = nullptr;
    if (auto err = gme_open_data(file.data(), file.size(), &emu, 32000)) throw std::runtime_error(err);
    std::unique_ptr<Music_Emu, decltype(&gme_delete)> guard(emu, gme_delete);
    gme_ignore_silence(emu, 1);
    if (auto err = gme_start_track(emu, 0)) throw std::runtime_error(err);
    std::vector<short> samples(end_ms * 64);
    if (auto err = gme_play(emu, samples.size(), samples.data())) throw std::runtime_error(err);
    return samples;
}

int peak(const pulsar::Bytes &file, int start_ms, int end_ms) {
    auto samples = render(file, end_ms);
    int result = 0;
    for (int i = start_ms * 64; i < end_ms * 64; ++i)
        result = std::max(result, std::abs(int(samples[i])));
    return result;
}

pulsar::Project probe_project() {
    pulsar::Project project;
    project.groups["default"] = {{0, 0, 0x93, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef}};
    return project;
}

pulsar::Bytes fixture(const std::string &source) {
    return pulsar::spc(probe_project(), pulsar::compile(source), "Probe");
}

int peak(const std::string &source, int start_ms = 600, int end_ms = 750, bool hurry = false) {
    auto file = fixture(source);
    if (hurry) file[0x100 + 0xf4] = 0xff; // $1DF9 timer warning
    int result = peak(file, start_ms, end_ms);
    std::cout << source << " peak " << result << "\n";
    return result;
}

const string patched = "#amk 4\n#option amk109hotpatch\n#0 @0 ";

Bytes global_fixture(int count) {
    auto project = probe_project();
    // The local directory has a silent sample at the same index as the global tone.
    project.groups["silent"] = {{0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0}};
    auto silent = std::make_shared<Song>(compile("#amk 4\n#samples { #silent }\n#0 r1", {{"silent", 1}}));
    auto tone = std::make_shared<Song>(compile(patched + "c2"));
    Build build;
    for (int id = 1; id <= count; ++id) {
        project.tracks.push_back({id, true, ""});
        build.songs[id] = id == count ? tone : silent;
    }
    auto image = base_image(project, build);
    image.local(project, *silent);
    auto file = spc(project, *silent, "Global");
    std::copy(image.ram.begin(), image.ram.end(), file.begin() + 0x100);
    file[0x1f6] = count;
    return file;
}

Bytes effect_fixture(bool pause, bool priority = false) {
    auto project = probe_project();
    project.instruments = {96, 96, 0, 0, 0, 0, 0, 127, 3};
    auto &effect = project.effects[0][1];
    if (priority) emit(effect, {0xe0, 0x20});
    if (pause) emit(effect, {0xfd, 1});
    append(effect, compile_effect("@0 c4"));
    auto file = spc(project, compile("#amk 2\n#0 r1"), "Effect");
    file[0x1f4] = 1;
    file[0x1f6] = pause ? 1 : 0;
    return file;
}

int crossings(const string &body, int start, int end) {
    auto audio = render(fixture(patched + body), end);
    int count = 0;
    for (int i = start * 64; i < end * 64; i += 2)
        if (audio[i - 2] <= 0 && audio[i] > 0) ++count;
    return count;
}

int pan_peak(int fill, const string &pan) {
    auto project = probe_project();
    // Neither fade nor music uses SFX. A bad pan subscript reads their instrument data.
    project.instruments = Bytes(135, fill);
    auto audio = render(spc(project, compile(patched + pan + " c4"), "Pan"), 50);
    int right = 0;
    for (int i = 1; i < int(audio.size()); i += 2)
        right = std::max(right, std::abs(int(audio[i])));
    return right;
}

bool playback_regressions() {
    bool ok = true;
    auto expect = [&](bool passed, const char *name) {
        if (!passed) std::cerr << "Playback regression: " << name << "\n";
        ok &= passed;
    };
    expect(peak(effect_fixture(false), 60, 240) > 100, "effect before music");
    expect(peak(effect_fixture(true), 60, 240) > 100, "pause effect");
    expect(peak(effect_fixture(false, true), 60, 240) > 100, "priority header is not note data");
    expect(peak(patched + "$FC$00$01$01$10 c2 r2") < 32, "timed direct GAIN");
    expect(peak(patched + "$FC$00$01$FF$00 c2 r2") < 32, "key-on direct GAIN");
    expect(peak(patched + "$FC$00$01$FF$00 (!!-1) c2 r2") > 100, "key-on reset");
    expect(peak(patched + "$FC$00$01$01$00 c2 r2") > 100, "256 tick wait");
    expect(peak(patched + "$E5$00$20$7F $FD $EB$00$08$0C $FE c2 r2") > 100, "off commands");
    // The extra commands shift the start by a fraction of a cycle.
    const auto plain = crossings("c2", 300, 500);
    expect(crossings("$EB$00$08$0C c2", 300, 500) > plain * 1.9, "octave envelope");
    expect(std::abs(crossings("$EB$00$08$0C $FE c2", 300, 500) - plain) <= 1, "pitch envelope off");
    expect(peak(patched + "$FA$FE$84$00 c4 [^4]2 r2") > 100, "extended loop lookahead mask");
    expect(peak(patched + "$FA$FE$02 c4 [^4]2 r2") < 32, "GAIN alone cannot enable loop lookahead");
    expect(peak(patched + "c4 $FD $FE $FA$FE$84$00 ^4 r2") > 100, "tie follows variable commands");
    for (int count : {51, 52, 254})
        expect(peak(global_fixture(count), 60, 250) > 100, "global slot lookup");
    expect(crossings("c1 & d4 r2", 1500, 1700) > crossings("c1 d4 r2", 1500, 1700) + 12,
           "bend after duration split");
    expect(crossings("n1F $F1$02$20$01 c2 r2", 250, 350) > 300, "noise survives echo setup");
    expect(crossings("n1F $FA$04$80 c2", 250, 350) > 300, "noise survives echo disable");
    expect(peak(patched + "c4 $FA $01 $00 ^4 r2") < 32, "GAIN during tie");
    expect(peak(patched + "c4 $ED $80 $00 ^4 r2") < 32, "envelope during tie");
    expect(peak("#amk 4\n(!1)[$FA $01 $00]\n#0 @0 (!1,1,$10) c2 r2") < 32, "remote GAIN");
    for (auto pan : {"y10 $DC $02 $14", "$DB $1F", "$DC $02 $1F"}) {
        int right = pan_peak(0, pan);
        expect(right == pan_peak(120, pan) && right < 200, "pan reads unrelated instrument bytes");
    }
    const auto loop = patched + "$EF$60$01$60 $F1$05$20$01 r8 / c8 r4";
    expect(peak(loop, 2100, 2140) > 32 && peak(loop, 2800, 2840) > 32, "intro echo across loops");
    expect(peak(loop, 1000, 3000) < 10000, "echo loop clipping");
    return ok;
}
} // namespace

int main() {
    if (!playback_regressions()) return 1;
    const std::string patched = "#amk 4\n#option amk109hotpatch\n";
    // Point the looping sample at $FF00, where even zero-delay echo would erase its BRR header.
    auto full = fixture(patched + "#0 @0 c2 r2");
    int directory = 0x100 + full[0x100 + 0x3f4] * 256;
    int start = 0x100 + full[directory] + 256 * full[directory + 1];
    std::copy_n(full.begin() + start, 9, full.begin() + 0x100 + 0xff00);
    full[directory] = full[directory + 2] = 0;
    full[directory + 1] = full[directory + 3] = 0xff;
    if (peak(full, 600, 750) < 32) return 1;

    if (peak("#amk 2\n#0 @0 c4 r4", 50, 250) < 32) return 1;
    for (auto body : {"c4 [^4]2", "[c4] ^4", "c4 [[^4]]2", "c4 [ [[^8]]2 ]"}) {
        if (peak(patched + "#3 @0 " + body + " r2") < 32) {
            std::cerr << "Silent after loop boundary: " << body << "\n";
            return 1;
        }
    }
    for (auto body : {"[[c4]]2 ^4", "[c4]2 ^4", "c4 [^8]3", "c4 [[^8]]3"}) {
        if (peak(patched + "#0 @0 " + body + " r2", 980, 1060) < 32) return 1;
    }
    if (peak("#amk 2\n#option tempoimmunity\n#3 @0 c2 r2") < 32) return 1;
    if (peak("#amk 4\n#0 @0 c4 [^4]2 r2") >= 32) return 1;
    if (peak(patched + "#0 @0 $FB $80 $04 $01 c4 r2") >= 32) return 1;
    // Without the patch, an arpeggio started in a rest plays the note before it again.
    if (peak("#amk 2\n#0 @0 c8 $FB $02 $06 $04 $07 r2^2") < 32) return 1;
    int smw = peak(patched + "#option smwvtable\n#0 @0 c2 r2");
    int nspc = peak(patched + "#option smwvtable\n#option nspcvtable\n#0 @0 c2 r2");
    if (smw < 32 || nspc <= smw) return 1;
    if (peak(patched + "#0 @0 c2 r2", 810, 840, true) >= 32 ||
        peak(patched + "#option tempoimmunity\n#0 @0 c2 r2", 810, 840, true) < 32)
        return 1;
}
