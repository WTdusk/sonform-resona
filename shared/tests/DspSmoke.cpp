#include "GranularEffect.h"
#include "ModalBankEngine.h"
#include "StereoCompressor.h"

int main() {
    constexpr double rate = 48000;
    handpan::ModalBankEngine engine;
    // Group 82 is just an ID. In a tie, the first root is used unless the caller overrides it.
    std::istringstream bank("family,group,root,velocity,mode,frequency,loss,left,right\n"
                            "example,82,24,127,0,300,1,0.01,0.01\n"
                            "example,82,26,127,0,440,1,0.02,0.02\n");
    engine.load(bank);
    engine.prepare(rate);
    if (!engine.strike("example", 82, 25, 1.0)) return 1;
    engine.tick();
    const auto nearest = engine.tick()[0];
    engine.reset();
    if (!engine.strike("example", 82, 25, 1.0, 26)) return 2;
    engine.tick();
    const auto selected = engine.tick()[0];
    const auto expected = [rate](int pitchOffset, double frequency, double gain) {
        const auto radians = 6.283185307179586 * frequency * std::pow(2., pitchOffset / 12.) / rate;
        return -gain * std::sin(radians) * std::exp(-1. / rate);
    };
    if (!(std::abs(nearest - expected(1, 300, 0.01)) < 1e-12 &&
          std::abs(selected - expected(-1, 440, 0.02)) < 1e-12)) return 3;

    GranularEffect grain;
    StereoCompressor compressor;
    grain.prepare(rate);
    compressor.prepare(rate);
    compressor.configure(-18., 3., 5., 40., true);
    const std::array<double, 2> input{0.2, -0.3};
    if (grain.tick(input) != std::array<double, 2>{}) return 4;
    for (int i = 0; i < 1000; ++i) compressor.tick(input);
    const auto compressed = compressor.tick(input);
    return compressed[0] > 0. && compressed[0] < input[0] &&
           std::abs(compressed[0] * input[1] - compressed[1] * input[0]) < 1e-12 ? 0 : 5;
}
