#include "pulsar/music.hpp"
#include <array>
#include <gme/gme.h>
#include <iostream>
#include <memory>
int main() {
    // One isolated note on a synthetic looping BRR waveform. No external game data.
    pulsar::Project project;
    project.groups["default"] = {{0, 0, 0x93, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef}};
    auto file = pulsar::spc(project, pulsar::compile("#amk 2\n#0 @0 c4 r4"), "Probe");
    Music_Emu *emu = nullptr;
    if (auto err = gme_open_data(file.data(), file.size(), &emu, 32000)) {
        std::cerr << err;
        return 1;
    }
    std::unique_ptr<Music_Emu, decltype(&gme_delete)> guard(emu, gme_delete);
    if (gme_start_track(emu, 0)) return 1;
    std::array<short, 32000> samples{};
    if (gme_play(emu, samples.size(), samples.data())) return 1;
    int peak = 0;
    for (int value : samples)
        peak = std::max(peak, std::abs(value));
    std::cout << "SPC peak: " << peak << "\n";
    return peak < 32;
}
