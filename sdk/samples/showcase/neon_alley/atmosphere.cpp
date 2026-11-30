// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Steam, mist and lightning (atmosphere.hpp). The puffs rise on their buoyancy, slow in the air and drift down the alley
// on its draught; the ground mist's sheets lie over the street and breathe. Each is coloured by the light where it is:
// a dim base, the lamp's warm light, the signs' colours and the lightning, falling off with distance.

#include "atmosphere.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "procedural_textures.hpp"
#include "signs.hpp"

namespace neon_alley {

namespace {

// --- Light in the air

Vector3 ColorOf(const float color[3])
{
    return Vector3{color[0], color[1], color[2]};
}

// How much of a light at distanceSquared reaches a puff: 1 / (1 + k d^2).
float Falloff(float distanceSquared, float k)
{
    return 1.0f / (1.0f + k * distanceSquared);
}

Vector3 LightAt(Vector3 position, const AirLights &lights, float flash)
{
    Vector3 light{0.10f, 0.11f, 0.14f};
    Vector3 toLamp = lights.lampBulb - position;
    light += Vector3{1.0f, 0.8f, 0.55f} * (0.9f * Falloff(xodk::math::Dot(toLamp, toLamp), 0.06f));
    for (int sign = 0; sign < NEON_SIGN_COUNT; sign++) {
        Vector3 toSign = SIGN_PLACEMENTS[sign].center - position;
        light += ColorOf(NEON_SIGNS[sign].color) * (0.9f * Falloff(xodk::math::Dot(toSign, toSign), 0.08f));
    }
    for (const NeonFixture &fixture : NEON_FIXTURES) {
        Vector3 toFixture = fixture.placement.center - position;
        light += fixture.glow * (0.7f * Falloff(xodk::math::Dot(toFixture, toFixture), 0.1f));
    }
    Vector3 toFinale = FINALE_PLACEMENT.center - position;
    light += ColorOf(FINALE_COLOR) * (lights.finaleBrightness * Falloff(xodk::math::Dot(toFinale, toFinale), 0.05f));
    light += Vector3{0.7f, 0.75f, 0.9f} * flash;
    return Vector3{std::min(light.x, 1.0f), std::min(light.y, 1.0f), std::min(light.z, 1.0f)};
}

// --- Steam

constexpr float STEAM_LIFE = 4.0f;
constexpr Vector3 DRAUGHT = {0.04f, 0.0f, -0.18f};  // metres a second per second
constexpr float BUOYANCY = 0.3f;

void EmitPuff(Atmosphere &atmosphere, const SteamVentPlacement &vent)
{
    std::uniform_real_distribution<float> spread(-1.0f, 1.0f);
    Puff &puff = atmosphere.steam[static_cast<size_t>(atmosphere.nextPuff)];
    atmosphere.nextPuff = (atmosphere.nextPuff + 1) % STEAM_PUFFS;
    puff.position = vent.position + Vector3{spread(atmosphere.random) * 0.25f, 0.05f, spread(atmosphere.random) * 0.25f};
    puff.velocity = vent.push * (1.0f + 0.2f * spread(atmosphere.random)) + Vector3{spread(atmosphere.random), 0.0f, spread(atmosphere.random)} * 0.12f;
    puff.age = 0.0f;
    puff.life = STEAM_LIFE * (0.8f + 0.2f * spread(atmosphere.random));
    puff.size = vent.size;
    puff.spin = spread(atmosphere.random) * 3.0f;
}

void UpdateSteam(Atmosphere &atmosphere, float seconds, const AirLights &lights)
{
    for (Puff &puff : atmosphere.steam) {
        if (puff.age >= puff.life)
            continue;
        puff.age += seconds;
        puff.position += puff.velocity * seconds;
        puff.velocity = puff.velocity * (1.0f - 0.35f * seconds) + (DRAUGHT + Vector3{0.0f, BUOYANCY, 0.0f}) * seconds;
        float progress = std::min(puff.age / puff.life, 1.0f);
        puff.color = LightAt(puff.position, lights, atmosphere.flash);
        puff.alpha = 0.6f * std::sin(std::numbers::pi_v<float> * progress) * (1.0f - 0.4f * progress);
    }
    for (int index = 0; index < STEAM_VENT_COUNT; index++) {
        const SteamVentPlacement &vent = STEAM_VENTS[index];
        float &since = atmosphere.sinceEmission[static_cast<size_t>(index)];
        since += seconds;
        // Half the vents' rate: each puff is blended over everything behind it, the costliest fill there is.
        float interval = 2.0f / vent.puffsPerSecond;
        while (since >= interval) {
            since -= interval;
            EmitPuff(atmosphere, vent);
        }
    }
}

// --- Mist

// The sheets' heights and densities, the street they cover (from MIST_NEAR_Z to MIST_FAR_Z, the walls' MIST_HALF_WIDTH
// either side), and the mist's own pale violet above the light it is in.
constexpr float MIST_HEIGHTS[MIST_SHEETS] = {0.15f, 0.3f};
constexpr float MIST_DENSITIES[MIST_SHEETS] = {0.25f, 0.18f};
constexpr float MIST_NEAR_Z = 3.0f;
constexpr float MIST_FAR_Z = -40.0f;
constexpr float MIST_HALF_WIDTH = 5.9f;
constexpr Vector3 MIST_GLOW = {0.1f, 0.1f, 0.15f};

void StartMist(Atmosphere &atmosphere)
{
    for (int sheet = 0; sheet < MIST_SHEETS; sheet++) {
        for (int row = 0; row <= MIST_ROWS; row++) {
            for (int column = 0; column <= MIST_COLUMNS; column++) {
                float x = -MIST_HALF_WIDTH + 2.0f * MIST_HALF_WIDTH * static_cast<float>(column) / MIST_COLUMNS;
                float z = MIST_NEAR_Z + (MIST_FAR_Z - MIST_NEAR_Z) * static_cast<float>(row) / MIST_ROWS;
                MistCorner &corner = atmosphere.mist[sheet][row * (MIST_COLUMNS + 1) + column];
                corner = MistCorner{Vector3{x, MIST_HEIGHTS[sheet], z}, Vector3{}, 0.0f};
            }
        }
    }
}

void UpdateMist(Atmosphere &atmosphere, float now, const AirLights &lights)
{
    for (int sheet = 0; sheet < MIST_SHEETS; sheet++) {
        for (MistCorner &corner : atmosphere.mist[sheet]) {
            Vector3 place = corner.position;
            float ends = SmoothStep(MIST_NEAR_Z, MIST_NEAR_Z - 4.0f, place.z) * SmoothStep(MIST_FAR_Z, MIST_FAR_Z + 5.0f, place.z);
            float walls = 0.55f + 0.45f * SmoothStep(MIST_HALF_WIDTH, MIST_HALF_WIDTH - 2.0f, std::fabs(place.x));
            float breathing = 0.85f + 0.15f * std::sin(now * 0.4f + place.z * 0.3f + static_cast<float>(sheet) * 1.7f);
            corner.alpha = MIST_DENSITIES[sheet] * ends * walls * breathing;
            Vector3 light = LightAt(place + Vector3{0.0f, 0.6f, 0.0f}, lights, atmosphere.flash) + MIST_GLOW;
            corner.color = Vector3{std::min(light.x, 1.0f), std::min(light.y, 1.0f), std::min(light.z, 1.0f)};
        }
    }
}

// --- Lightning

constexpr float AFTERGLOW_SECONDS = 0.35f;

// Seconds from a to b at random.
float Between(Atmosphere &atmosphere, float a, float b)
{
    return std::uniform_real_distribution<float>(a, b)(atmosphere.random);
}

void BeginStrike(Atmosphere &atmosphere, float now)
{
    Lightning &lightning = atmosphere.lightning;
    lightning.flashesLeft = std::uniform_int_distribution<int>(2, 3)(atmosphere.random);
    lightning.flashOn = false;
    lightning.phaseLeft = 0.0f;
    lightning.strobes = 0;
    lightning.strength = Between(atmosphere, 0.6f, 1.0f);
    lightning.nextStrike = now + Between(atmosphere, 10.0f, 24.0f);
}

void UpdateLightning(Atmosphere &atmosphere, float seconds, float now)
{
    Lightning &lightning = atmosphere.lightning;
    lightning.newStrobe = 0;
    if (now >= lightning.nextStrike && lightning.flashesLeft == 0)
        BeginStrike(atmosphere, now);
    lightning.afterglow *= std::exp(-seconds / AFTERGLOW_SECONDS * 3.0f);
    if (lightning.flashesLeft > 0 || lightning.flashOn) {
        lightning.phaseLeft -= seconds;
        if (lightning.phaseLeft <= 0.0f) {
            if (lightning.flashOn) {
                lightning.flashOn = false;
                lightning.phaseLeft = Between(atmosphere, 0.05f, 0.13f);
                lightning.afterglow = std::max(lightning.afterglow, 0.45f * lightning.flashLevel);
            } else if (lightning.flashesLeft > 0) {
                lightning.flashOn = true;
                lightning.flashesLeft--;
                lightning.newStrobe = ++lightning.strobes;
                lightning.flashLevel = Between(atmosphere, 0.7f, 1.0f);
                lightning.phaseLeft = Between(atmosphere, 0.04f, 0.09f);
            }
        }
    }
    atmosphere.flash = std::max(lightning.flashOn ? lightning.flashLevel : 0.0f, lightning.afterglow);
}

// --- Rain on the water

constexpr float IMPACTS_PER_SECOND = 90.0f;  // at full rain, near the camera
constexpr float IMPACT_SECONDS = 0.65f;
constexpr float DRIP_IMPACT_SECONDS = 1.2f;
constexpr float DRIP_FALL_SPEED = 7.5f;

// The places drips fall from: under the fire escapes' landings, the HOTEL blade and two signs (x, z, the height they
// fall from), onto the street's edge.
struct DripSource {
    float x;
    float z;
    float height;
};

constexpr DripSource DRIP_PLACES[] = {
    {4.35f, -18.2f, 3.94f}, {4.35f, -20.1f, 3.94f}, {-4.35f, -29.0f, 3.94f}, {-4.35f, -31.4f, 3.94f},
    {4.4f, -23.4f, 4.4f},   {-4.4f, -14.2f, 2.8f},  {4.4f, -7.0f, 4.0f},
};

void StartImpact(Atmosphere &atmosphere, Vector3 position, bool drip)
{
    Impact &impact = atmosphere.impacts[static_cast<size_t>(atmosphere.nextImpact)];
    atmosphere.nextImpact = (atmosphere.nextImpact + 1) % RAIN_IMPACTS;
    impact.position = position;
    impact.age = 0.0f;
    impact.life = drip ? DRIP_IMPACT_SECONDS : IMPACT_SECONDS * Between(atmosphere, 0.8f, 1.2f);
    impact.size = drip ? Between(atmosphere, 0.9f, 1.2f) : Between(atmosphere, 0.35f, 0.6f);
    impact.drip = drip;
}

void UpdateImpacts(Atmosphere &atmosphere, float seconds, const AirLights &lights)
{
    for (Impact &impact : atmosphere.impacts) {
        if (impact.age < impact.life)
            impact.age += seconds;
    }
    // Drops land at random on the wet street ahead of the camera: only where water stands (tried a few times).
    atmosphere.sinceImpact += seconds * IMPACTS_PER_SECOND * lights.rain;
    while (atmosphere.sinceImpact >= 1.0f) {
        atmosphere.sinceImpact -= 1.0f;
        for (int attempt = 0; attempt < 4; attempt++) {
            Vector3 forward = lights.cameraForward;
            float distance = Between(atmosphere, 0.5f, 14.0f);
            float x = std::clamp(lights.cameraPosition.x + forward.x * distance + Between(atmosphere, -3.0f, 3.0f), -4.4f, 4.4f);
            float z = std::clamp(lights.cameraPosition.z + forward.z * distance + Between(atmosphere, -3.0f, 3.0f), -39.8f, -0.2f);
            if (StreetWetness(x, z) > 0.55f) {
                StartImpact(atmosphere, Vector3{x, 0.012f, z}, false);
                break;
            }
        }
    }
    // Drips: each place lets a drop go every second or so; the drop falls, then rings out where it lands.
    for (size_t place = 0; place < std::size(DRIP_PLACES); place++) {
        Drip &drip = atmosphere.drips[place];
        if (drip.height > 0.0f) {
            drip.height -= DRIP_FALL_SPEED * seconds;
            if (drip.height <= 0.0f)
                StartImpact(atmosphere, Vector3{DRIP_PLACES[place].x, 0.012f, DRIP_PLACES[place].z}, true);
            continue;
        }
        drip.untilNext -= seconds;
        if (drip.untilNext <= 0.0f) {
            drip.height = DRIP_PLACES[place].height;
            drip.untilNext = Between(atmosphere, 0.8f, 1.8f);
        }
    }
}

}  // namespace

void StartAtmosphere(Atmosphere &atmosphere)
{
    atmosphere = {};
    atmosphere.random.seed(1982);
    atmosphere.lightning.nextStrike = 12.0f;
    StartMist(atmosphere);
    static_assert(std::size(DRIP_PLACES) == DRIP_PLACES_COUNT);
    for (size_t place = 0; place < std::size(DRIP_PLACES); place++)
        atmosphere.drips[place].untilNext = 0.3f * static_cast<float>(place);
}

AirEvents UpdateAtmosphere(Atmosphere &atmosphere, float seconds, float now, const AirLights &lights)
{
    UpdateLightning(atmosphere, seconds, now);
    UpdateSteam(atmosphere, seconds, lights);
    UpdateMist(atmosphere, now, lights);
    UpdateImpacts(atmosphere, seconds, lights);
    return AirEvents{atmosphere.lightning.newStrobe, atmosphere.lightning.strength};
}

Vector3 DripPlace(int place)
{
    const DripSource &drip = DRIP_PLACES[place];
    return Vector3{drip.x, drip.height, drip.z};
}

void StrikeLightning(Atmosphere &atmosphere, float now)
{
    if (atmosphere.lightning.flashesLeft == 0 && !atmosphere.lightning.flashOn)
        BeginStrike(atmosphere, now);
}

}  // namespace neon_alley
