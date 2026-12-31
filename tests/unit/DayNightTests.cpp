#include "studio/engine/PresetBlend.h"
#include "studio/ui/DayNightPolicy.h"

#include <cstdio>

using namespace studio;

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); failures += !ok; };

    engine::PresetEntry day, night;
    day.name = L"day"; night.name = L"night";
    day.chain.nodeCount = 1; day.chain.nodes[0].type = engine::EffectType::NrEnhance; day.chain.nodes[0].enabled = true;
    night.chain = day.chain;
    day.chain.nodes[0].nr.residual.total = 0.5f; night.chain.nodes[0].nr.residual.total = 1.5f;
    night.chain.nodes[0].nr.model.tone = 0.2f; day.color.exposure = 0; night.color.exposure = 1;
    using O = engine::BlendObstacle;
    check(engine::blendObstacle(day, night) == O::None, "two looks on the same base can be mixed");
    const auto half = engine::blendPresets(day, night, 0.5f);
    check(half.chain.nodes[0].nr.residual.total == 1.f && std::abs(half.chain.nodes[0].nr.model.tone - 0.6f) < 1e-5f && half.color.exposure == 0.5f, "halfway values");
    check(engine::blendPresets(day, night, 0) == day && engine::blendPresets(day, night, 1) == night, "the ends are the presets themselves");
    const auto obstacle = [&](auto change) { auto other = night; change(other); return engine::blendObstacle(day, other); };
    check(obstacle([](auto& e) { e.chain.nodes[0].nr.model.performance = !e.chain.nodes[0].nr.model.performance; }) == O::NrModel, "another NR model is named");
    check(obstacle([](auto& e) { e.chain.nodes[0].nr.sizePolicy = pipeline::nrSizePolicyForPercent(50); }) == O::NrSize, "another NR size is named");
    check(obstacle([](auto& e) { e.chain.nodeCount = 2; }) == O::Stages, "another number of layers is named");
    check(obstacle([](auto& e) { e.chain.fgMultiplier = 4; }) == O::FrameGeneration, "another multiplier is named");
    check(obstacle([](auto& e) { e.kind = engine::ChainMode::Node; }) == O::NodeMode, "node presets are refused");
    check(obstacle([](auto& e) { e.chain.nodes[0].nr.residual.correction.enabled = true; }) == O::Other, "a switch in the NR layer is not a gradual change");
    check(obstacle([](auto& e) { e.chain.nodes[0].nr.residual.fineTune.maxBrighten = 1; }) == O::Other, "a limit that is off on one side is not mixed");

    ui::DayNightPolicy p;
    check(p.target(p.threshold * 1.5) == 0 && p.target(p.threshold * 0.6) == 1, "bright is day, dark is night");
    check(p.update(60, 0.25) == 0, "the first measurement applies at once");
    double last = 0, largest = 0;
    int steps = 0;
    while (p.weight() < 1 && steps < 200) { const double w = p.update(3, 0.25); check(w >= last, "steady way to night") ; largest = std::max(largest, w - last); last = w; ++steps; }
    check(steps > 12 && steps < 80 && largest < 0.15, "a cut to a dark scene is a gradual change of a few seconds");
    const double before = p.weight();
    check(p.update(-1, 0.25) == before, "a loading screen holds the look");
    ui::DayNightPolicy hard; hard.smooth = false; hard.delay = 4;
    hard.update(60, 0.25);
    for (int i = 0; i < 12; ++i) hard.update(2, 0.25);
    check(hard.remaining() == 1, "the time left before the switch is announced");
    hard.update(60, 0.25);
    check(hard.remaining() == 0, "and cleared when the scene comes back");
    check(hard.weight() == 0, "three dark seconds do not switch");
    for (int i = 0; i < 17; ++i) hard.update(2, 0.25);
    check(hard.weight() == 1, "a lasting dark scene does");
    std::printf("day-night failures=%d\n", failures);
    return failures != 0;
}
