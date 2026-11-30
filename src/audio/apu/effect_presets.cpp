// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The effects API's tables (<xodk/audio/effects.hpp>): the I3DL2 guideline's environments, the effects' DirectX 8
// defaults, and the names of presets, effect types and speaker modes. Plain code with no hardware access, so
// tests/apu_effects_host compiles it too.

#include <xodk/audio/effects.hpp>

namespace xodk::audio::apu {

// --- The reverb's environments

I3DL2Reverb GetReverbPreset(ReverbPreset preset)
{
    // The I3DL2 guideline's environments, in its parameter order: room, room HF, rolloff, decay time, decay HF ratio,
    // reflections, reflections delay, reverb, reverb delay, diffusion, density, HF reference.
    static constexpr I3DL2Reverb PRESETS[REVERB_PRESET_COUNT] = {
        {-1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f},
        {-1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f},
        {-1000, -6000, 0.0f, 0.17f, 0.10f, -1204, 0.001f, 207, 0.002f, 100.0f, 100.0f, 5000.0f},
        {-1000, -454, 0.0f, 0.40f, 0.83f, -1646, 0.002f, 53, 0.003f, 100.0f, 100.0f, 5000.0f},
        {-1000, -1200, 0.0f, 1.49f, 0.54f, -370, 0.007f, 1030, 0.011f, 100.0f, 60.0f, 5000.0f},
        {-1000, -6000, 0.0f, 0.50f, 0.10f, -1376, 0.003f, -1104, 0.004f, 100.0f, 100.0f, 5000.0f},
        {-1000, -300, 0.0f, 2.31f, 0.64f, -711, 0.012f, 83, 0.017f, 100.0f, 100.0f, 5000.0f},
        {-1000, -476, 0.0f, 4.32f, 0.59f, -789, 0.020f, -289, 0.030f, 100.0f, 100.0f, 5000.0f},
        {-1000, -500, 0.0f, 3.92f, 0.70f, -1230, 0.020f, -2, 0.029f, 100.0f, 100.0f, 5000.0f},
        {-1000, 0, 0.0f, 2.91f, 1.30f, -602, 0.015f, -302, 0.022f, 100.0f, 100.0f, 5000.0f},
        {-1000, -698, 0.0f, 7.24f, 0.33f, -1166, 0.020f, 16, 0.030f, 100.0f, 100.0f, 5000.0f},
        {-1000, -1000, 0.0f, 10.05f, 0.23f, -602, 0.020f, 198, 0.030f, 100.0f, 100.0f, 5000.0f},
        {-1000, -4000, 0.0f, 0.30f, 0.10f, -1831, 0.002f, -1630, 0.030f, 100.0f, 100.0f, 5000.0f},
        {-1000, -300, 0.0f, 1.49f, 0.59f, -1219, 0.007f, 441, 0.011f, 100.0f, 100.0f, 5000.0f},
        {-1000, -237, 0.0f, 2.70f, 0.79f, -1214, 0.013f, 395, 0.020f, 100.0f, 100.0f, 5000.0f},
        {-1000, -270, 0.0f, 1.49f, 0.86f, -1204, 0.007f, -4, 0.011f, 100.0f, 100.0f, 5000.0f},
        {-1000, -3300, 0.0f, 1.49f, 0.54f, -2560, 0.162f, -613, 0.088f, 79.0f, 100.0f, 5000.0f},
        {-1000, -800, 0.0f, 1.49f, 0.67f, -2273, 0.007f, -2217, 0.011f, 50.0f, 100.0f, 5000.0f},
        {-1000, -2500, 0.0f, 1.49f, 0.21f, -2780, 0.300f, -2014, 0.100f, 27.0f, 100.0f, 5000.0f},
        {-1000, -1000, 0.0f, 1.49f, 0.83f, -10000, 0.061f, 500, 0.025f, 100.0f, 100.0f, 5000.0f},
        {-1000, -2000, 0.0f, 1.49f, 0.50f, -2466, 0.179f, -2514, 0.100f, 21.0f, 100.0f, 5000.0f},
        {-1000, 0, 0.0f, 1.65f, 1.50f, -1363, 0.008f, -1153, 0.012f, 100.0f, 100.0f, 5000.0f},
        {-1000, -1000, 0.0f, 2.81f, 0.14f, 429, 0.014f, 648, 0.021f, 80.0f, 60.0f, 5000.0f},
        {-1000, -4000, 0.0f, 1.49f, 0.10f, -449, 0.007f, 1700, 0.011f, 100.0f, 100.0f, 5000.0f},
        {-1000, -600, 0.0f, 1.10f, 0.83f, -400, 0.005f, 500, 0.010f, 100.0f, 100.0f, 5000.0f},
        {-1000, -600, 0.0f, 1.30f, 0.83f, -1000, 0.010f, -200, 0.020f, 100.0f, 100.0f, 5000.0f},
        {-1000, -600, 0.0f, 1.50f, 0.83f, -1600, 0.020f, -1000, 0.040f, 100.0f, 100.0f, 5000.0f},
        {-1000, -600, 0.0f, 1.80f, 0.70f, -1300, 0.015f, -800, 0.030f, 100.0f, 100.0f, 5000.0f},
        {-1000, -600, 0.0f, 1.80f, 0.70f, -2000, 0.030f, -1400, 0.060f, 100.0f, 100.0f, 5000.0f},
        {-1000, -200, 0.0f, 1.30f, 0.90f, 0, 0.002f, 0, 0.010f, 100.0f, 75.0f, 5000.0f},
    };
    uint32_t index = static_cast<uint32_t>(preset);
    return PRESETS[index < REVERB_PRESET_COUNT ? index : 0];
}

const char *DescribeReverbPreset(ReverbPreset preset)
{
    static constexpr const char *NAMES[REVERB_PRESET_COUNT] = {
        "Default",     "Generic",      "Padded cell", "Room",          "Bathroom",    "Living room",      "Stone room",   "Auditorium",
        "Concert hall", "Cave",        "Arena",       "Hangar",        "Carpeted hallway", "Hallway",     "Stone corridor", "Alley",
        "Forest",      "City",         "Mountains",   "Quarry",        "Plain",       "Parking lot",      "Sewer pipe",   "Underwater",
        "Small room",  "Medium room",  "Large room",  "Medium hall",   "Large hall",  "Plate",
    };
    uint32_t index = static_cast<uint32_t>(preset);
    return index < REVERB_PRESET_COUNT ? NAMES[index] : "Unknown";
}

// --- Effects

const char *DescribeEffectType(EffectType type)
{
    switch (type) {
    case EffectType::CHORUS:
        return "Chorus";
    case EffectType::COMPRESSOR:
        return "Compressor";
    case EffectType::DISTORTION:
        return "Distortion";
    case EffectType::ECHO:
        return "Echo";
    case EffectType::FLANGER:
        return "Flanger";
    case EffectType::GARGLE:
        return "Gargle";
    case EffectType::PARAMETRIC_EQUALIZER:
        return "Parametric equalizer";
    }
    return "Unknown";
}

EffectParameters DefaultEffectParameters(EffectType type)
{
    EffectParameters parameters{};
    parameters.type = type;
    switch (type) {
    case EffectType::CHORUS:
        parameters.chorus = ChorusParameters{50.0f, 10.0f, 25.0f, 1.1f, Waveform::SINE, 16.0f, 90};
        break;
    case EffectType::COMPRESSOR:
        parameters.compressor = CompressorParameters{0.0f, 10.0f, 200.0f, -20.0f, 3.0f};
        break;
    case EffectType::DISTORTION:
        parameters.distortion = DistortionParameters{-18.0f, 15.0f, 2400.0f, 2400.0f, 8000.0f};
        break;
    case EffectType::ECHO:
        parameters.echo = EchoParameters{50.0f, 50.0f, 500.0f, 500.0f, false};
        break;
    case EffectType::FLANGER:
        parameters.flanger = FlangerParameters{50.0f, 100.0f, -50.0f, 0.25f, Waveform::SINE, 2.0f, 0};
        break;
    case EffectType::GARGLE:
        parameters.gargle = GargleParameters{20.0f, Waveform::TRIANGLE};
        break;
    case EffectType::PARAMETRIC_EQUALIZER:
        parameters.equalizer = ParametricEqualizerParameters{8000.0f, 12.0f, 0.0f};
        break;
    }
    return parameters;
}

// --- The output

const char *DescribeSpeakerMode(SpeakerMode mode)
{
    switch (mode) {
    case SpeakerMode::STEREO:
        return "Stereo";
    case SpeakerMode::MONO:
        return "Mono";
    case SpeakerMode::SURROUND:
        return "Surround";
    }
    return "Unknown";
}

}  // namespace xodk::audio::apu
