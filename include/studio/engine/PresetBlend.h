#pragma once

// 日夜自动预设: a preset between two presets. Only values the running graph takes live are
// mixed (NR strength, residual, correction, fine tune, colour numbers). Everything that
// would rebuild it (model, size, stages, frame generation) has to match; blendObstacle
// names the first thing that does not, and the caller switches in one step instead.

#include "studio/engine/PresetLibrary.h"

#include <algorithm>

namespace studio::engine {

inline float blendValue(float a, float b, float w) { return w <= 0 ? a : w >= 1 ? b : a + (b - a) * w; }

namespace blend_detail {
// 0 switches these limits off, so the way from 0 to a value is not a gradual change.
inline void limit(float& out, float a, float b, float w) { if (a > 0 && b > 0) out = blendValue(a, b, w); }

inline void nr(ChainNrParams& out, const ChainNrParams& a, const ChainNrParams& b, float w) {
    for (auto field : {&NrSettings::intensity, &NrSettings::tone, &NrSettings::structure})
        out.model.*field = blendValue(a.model.*field, b.model.*field, w);
    if (a.model.skin >= 0 && b.model.skin >= 0) out.model.skin = blendValue(a.model.skin, b.model.skin, w);
    for (auto field : {&ResidualSettings::total, &ResidualSettings::darken, &ResidualSettings::brighten,
                       &ResidualSettings::color, &ResidualSettings::luminance})
        out.residual.*field = blendValue(a.residual.*field, b.residual.*field, w);
    using C = NrCorrectionSettings;
    for (auto field : {&C::hue, &C::chroma, &C::highlight, &C::compression, &C::neutral, &C::colorKeep, &C::lumaKeep, &C::shadow})
        out.residual.correction.*field = blendValue(a.residual.correction.*field, b.residual.correction.*field, w);
    // 0 turns the history pass off.
    limit(out.residual.correction.stability, a.residual.correction.stability, b.residual.correction.stability, w);
    limit(out.residual.correction.autoAmount, a.residual.correction.autoAmount, b.residual.correction.autoAmount, w);
    using F = NrFineTuneSettings;
    for (auto field : {&F::hue, &F::shadows, &F::midtones, &F::highlights, &F::tone, &F::texture, &F::clarity, &F::radius, &F::darkHalo, &F::brightHalo})
        out.residual.fineTune.*field = blendValue(a.residual.fineTune.*field, b.residual.fineTune.*field, w);
    for (auto field : {&F::maxBrighten, &F::maxDarken, &F::maxChroma})
        limit(out.residual.fineTune.*field, a.residual.fineTune.*field, b.residual.fineTune.*field, w);
    out.stackStrength = blendValue(a.stackStrength, b.stackStrength, w);
    out.stackDetail = blendValue(a.stackDetail, b.stackDetail, w);
    limit(out.stackLimit, a.stackLimit, b.stackLimit, w);
}

inline void color(ColorSettings& out, const ColorSettings& a, const ColorSettings& b, float w) {
    using C = ColorSettings;
    for (auto field : {&C::temperature, &C::tint, &C::exposure, &C::contrast, &C::highlights, &C::shadows, &C::whites, &C::blacks,
                       &C::texture, &C::clarity, &C::dehaze, &C::vibrance, &C::saturation, &C::paramHighlights, &C::paramLights,
                       &C::paramDarks, &C::paramShadows, &C::lutStrength, &C::calibrationShadowTint})
        out.*field = blendValue(a.*field, b.*field, w);
    for (auto bands : {&C::mixerHue, &C::mixerSaturation, &C::mixerLuminance, &C::blackWhiteMix})
        for (size_t i = 0; i < (out.*bands).size(); ++i) (out.*bands)[i] = blendValue((a.*bands)[i], (b.*bands)[i], w);
}

inline void entry(PresetEntry& out, const PresetEntry& a, const PresetEntry& b, float w) {
    color(out.color, a.color, b.color, w);
    for (uint32_t i = 0; i < std::min(a.chain.nodeCount, b.chain.nodeCount); ++i) {
        nr(out.chain.nodes[i].nr, a.chain.nodes[i].nr, b.chain.nodes[i].nr, w);
        color(out.chain.nodes[i].color, a.chain.nodes[i].color, b.chain.nodes[i].color, w);
        out.chain.nodes[i].viewX = a.chain.nodes[i].viewX;
        out.chain.nodes[i].viewY = a.chain.nodes[i].viewY;
    }
}
}

enum class BlendObstacle { None, NodeMode, Contents, Stages, NrModel, NrSize, FrameGeneration, Other };

inline BlendObstacle blendObstacle(const PresetEntry& a, const PresetEntry& b) {
    if (a.kind != ChainMode::List || b.kind != ChainMode::List) return BlendObstacle::NodeMode;
    if (a.contents != b.contents) return BlendObstacle::Contents;
    if (a.chain.nodeCount != b.chain.nodeCount) return BlendObstacle::Stages;
    for (uint32_t i = 0; i < a.chain.nodeCount; ++i) {
        const auto &x = a.chain.nodes[i], &y = b.chain.nodes[i];
        if (x.type != y.type || x.enabled != y.enabled) return BlendObstacle::Stages;
        if (x.type != EffectType::NrEnhance) continue;
        if (x.nr.runtime != y.nr.runtime || x.nr.model.performance != y.nr.model.performance || x.nr.model.style != y.nr.model.style)
            return BlendObstacle::NrModel;
        if (x.nr.sizePolicy != y.nr.sizePolicy) return BlendObstacle::NrSize;
    }
    if (a.chain.fgMultiplier != b.chain.fgMultiplier || a.fg != b.fg) return BlendObstacle::FrameGeneration;
    // With the live values of a in place of its own, b has to be a.
    auto rest = b;
    blend_detail::entry(rest, a, b, 0);
    rest.name = a.name; rest.note = a.note; rest.builtin = a.builtin;
    rest.audioSync = a.audioSync; rest.audioOffsetMs = a.audioOffsetMs;
    return rest == a ? BlendObstacle::None : BlendObstacle::Other;
}

// weight 0 is a, 1 is b. Only for a pair without an obstacle.
inline PresetEntry blendPresets(const PresetEntry& a, const PresetEntry& b, float weight) {
    if (weight >= 1) return b;
    auto out = a;
    blend_detail::entry(out, a, b, weight);
    return out;
}
}
