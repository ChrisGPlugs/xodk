// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL3's haptic driver (src/haptic/SDL_syshaptic.h, in place of SDL's dummy one): each game controller with rumble
// motors (src/engines/sdl3/joystick) is a haptic device with left-right effects (EFFECT_COUNT of them, SDL's simple
// rumble taking one; the one run last plays), the large magnitude on the left (low-frequency) motor and the small one
// on the right. A haptic device holds its joystick open and plays the effect
// with SDL_RumbleJoystick, so SDL's joystick update stops it when its time is up. Haptic devices are listed while SDL's
// joystick subsystem runs. SDL 3 opens a gamepad's haptic device by its haptic ID (SDL_GetHaptics, SDL_OpenHaptic);
// SDL_OpenHapticFromJoystick takes gamepads only with the SDL2_COMPAT hint set (as sdl2-compat sets it), and other
// joysticks always.

#include "joystick/sdl_joystick.h"

#include <../src/haptic/SDL_syshaptic.h>
#include <../src/joystick/SDL_sysjoystick.h>

// A haptic device's joystick (SDL names the type).
struct haptic_hwdata {
    SDL_Joystick *joystick;
};

// An effect's driver data; the effect itself is in SDL's haptic_effect.
struct haptic_hweffect {
    bool playing;
};

extern "C" SDL_JoystickDriver SDL_DUMMY_JoystickDriver;

namespace xodk::input::sdl {

namespace {

constexpr int EFFECT_COUNT = 4;

// Fills in a haptic device for the joystick with instanceId and opens the joystick for it.
bool OpenHaptic(SDL_Haptic *haptic, SDL_JoystickID instanceId)
{
    if (!SDL_WasInit(SDL_INIT_JOYSTICK) || !CanRumble(instanceId))
        return SDL_SetError("Haptic: the joystick has no rumble motors");
    auto *data = static_cast<haptic_hwdata *>(SDL_calloc(1, sizeof(haptic_hwdata)));
    auto *effects = static_cast<haptic_effect *>(SDL_calloc(EFFECT_COUNT, sizeof(haptic_effect)));
    SDL_Joystick *joystick = data != nullptr && effects != nullptr ? SDL_OpenJoystick(instanceId) : nullptr;
    if (joystick == nullptr) {
        SDL_free(data);
        SDL_free(effects);
        return false;
    }
    data->joystick = joystick;
    haptic->hwdata = data;
    haptic->instance_id = instanceId;
    haptic->name = SDL_strdup(NameOf(instanceId));
    haptic->effects = effects;
    haptic->neffects = EFFECT_COUNT;
    haptic->nplaying = 1;
    haptic->supported = SDL_HAPTIC_LEFTRIGHT | SDL_HAPTIC_STATUS;
    haptic->naxes = 0;
    return true;
}

// Plays a left-right effect for its length times iterations (SDL caps a rumble at SDL_MAX_RUMBLE_DURATION_MS).
bool Play(SDL_Haptic *haptic, const SDL_HapticLeftRight &effect, Uint32 iterations)
{
    Uint64 length = effect.length == SDL_HAPTIC_INFINITY || iterations == SDL_HAPTIC_INFINITY
                        ? SDL_MAX_RUMBLE_DURATION_MS
                        : static_cast<Uint64>(effect.length) * SDL_max(iterations, 1u);
    auto duration = static_cast<Uint32>(SDL_min(length, static_cast<Uint64>(SDL_MAX_RUMBLE_DURATION_MS)));
    return SDL_RumbleJoystick(haptic->hwdata->joystick, effect.large_magnitude, effect.small_magnitude, duration);
}

}  // namespace

}  // namespace xodk::input::sdl

using namespace xodk::input::sdl;

extern "C" bool SDL_SYS_HapticInit(void)
{
    return true;
}

extern "C" int SDL_SYS_NumHaptics(void)
{
    return SDL_WasInit(SDL_INIT_JOYSTICK) ? CountRumbleJoysticks() : 0;
}

extern "C" SDL_HapticID SDL_SYS_HapticInstanceID(int index)
{
    return RumbleJoystickAt(index);
}

extern "C" const char *SDL_SYS_HapticName(int index)
{
    return NameOf(RumbleJoystickAt(index));
}

extern "C" bool SDL_SYS_HapticOpen(SDL_Haptic *haptic)
{
    return OpenHaptic(haptic, haptic->instance_id);
}

extern "C" int SDL_SYS_HapticMouse(void)
{
    return -1;
}

extern "C" bool SDL_SYS_JoystickIsHaptic(SDL_Joystick *joystick)
{
    return joystick->driver == &SDL_DUMMY_JoystickDriver && CanRumble(joystick->instance_id);
}

extern "C" bool SDL_SYS_HapticOpenFromJoystick(SDL_Haptic *haptic, SDL_Joystick *joystick)
{
    return OpenHaptic(haptic, joystick->instance_id);
}

extern "C" bool SDL_SYS_JoystickSameHaptic(SDL_Haptic *haptic, SDL_Joystick *joystick)
{
    return haptic->hwdata != nullptr && haptic->instance_id == joystick->instance_id;
}

extern "C" void SDL_SYS_HapticClose(SDL_Haptic *haptic)
{
    if (haptic->hwdata == nullptr)
        return;
    static_cast<void>(SDL_RumbleJoystick(haptic->hwdata->joystick, 0, 0, 0));
    SDL_CloseJoystick(haptic->hwdata->joystick);
    SDL_free(haptic->hwdata);
    haptic->hwdata = nullptr;
    SDL_free(haptic->effects);
    haptic->effects = nullptr;
    haptic->neffects = 0;
}

extern "C" void SDL_SYS_HapticQuit(void)
{
    // The haptic devices are closed by SDL before this; the joysticks belong to the joystick driver.
}

extern "C" bool SDL_SYS_HapticNewEffect(SDL_Haptic *, struct haptic_effect *effect, const SDL_HapticEffect *base)
{
    if (base->type != SDL_HAPTIC_LEFTRIGHT)
        return SDL_Unsupported();
    effect->hweffect = static_cast<haptic_hweffect *>(SDL_calloc(1, sizeof(haptic_hweffect)));
    return effect->hweffect != nullptr;
}

extern "C" bool SDL_SYS_HapticUpdateEffect(SDL_Haptic *haptic, struct haptic_effect *effect, const SDL_HapticEffect *data)
{
    if (data->type != SDL_HAPTIC_LEFTRIGHT)
        return SDL_Unsupported();
    // A playing effect takes its new strength at once.
    if (effect->hweffect->playing)
        return Play(haptic, data->leftright, 1);
    return true;
}

extern "C" bool SDL_SYS_HapticRunEffect(SDL_Haptic *haptic, struct haptic_effect *effect, Uint32 iterations)
{
    for (int index = 0; index < haptic->neffects; index++) {
        if (haptic->effects[index].hweffect != nullptr)
            haptic->effects[index].hweffect->playing = false;
    }
    effect->hweffect->playing = true;
    return Play(haptic, effect->effect.leftright, iterations);
}

extern "C" bool SDL_SYS_HapticStopEffect(SDL_Haptic *haptic, struct haptic_effect *effect)
{
    effect->hweffect->playing = false;
    return SDL_RumbleJoystick(haptic->hwdata->joystick, 0, 0, 0);
}

extern "C" void SDL_SYS_HapticDestroyEffect(SDL_Haptic *haptic, struct haptic_effect *effect)
{
    if (effect->hweffect->playing)
        static_cast<void>(SDL_RumbleJoystick(haptic->hwdata->joystick, 0, 0, 0));
    SDL_free(effect->hweffect);
    effect->hweffect = nullptr;
}

// Playing while the joystick's rumble has not run out.
extern "C" int SDL_SYS_HapticGetEffectStatus(SDL_Haptic *haptic, struct haptic_effect *effect)
{
    if (!effect->hweffect->playing)
        return 0;
    SDL_Joystick *joystick = haptic->hwdata->joystick;
    SDL_LockJoysticks();
    bool rumbling = joystick->rumble_expiration != 0;
    SDL_UnlockJoysticks();
    if (!rumbling)
        effect->hweffect->playing = false;
    return rumbling ? 1 : 0;
}

extern "C" bool SDL_SYS_HapticSetGain(SDL_Haptic *, int)
{
    return SDL_Unsupported();
}

extern "C" bool SDL_SYS_HapticSetAutocenter(SDL_Haptic *, int)
{
    return SDL_Unsupported();
}

extern "C" bool SDL_SYS_HapticPause(SDL_Haptic *)
{
    return SDL_Unsupported();
}

extern "C" bool SDL_SYS_HapticResume(SDL_Haptic *)
{
    return SDL_Unsupported();
}

extern "C" bool SDL_SYS_HapticStopAll(SDL_Haptic *haptic)
{
    for (int index = 0; index < haptic->neffects; index++) {
        if (haptic->effects[index].hweffect != nullptr)
            haptic->effects[index].hweffect->playing = false;
    }
    return SDL_RumbleJoystick(haptic->hwdata->joystick, 0, 0, 0);
}
