// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// SDL game: a small, complete 2D title to start your own from. Gems and rocks fall; move the catcher with the left
// stick or the D-pad, catch the gems for points and dodge the rocks, which cost a life. It has what every title needs,
// laid out to be copied:
//   - a state machine: title screen, playing, a pause menu, game over (enum Screen, one input and one draw case each);
//   - a fixed timestep: the world moves in steps of 1/60 s whatever the frame rate, the frame draws what it has;
//   - sprites made at start-up from pixel functions into SDL textures (no image files);
//   - text with SDL_ttf (the font is built into the XBE);
//   - SDL_mixer: sound effects synthesised at start-up, a music track streamed from the disc and looped;
//   - XODK UI's widgets over SDL's frame (ui::OpenOverlay) for the buttons and the pause menu.
// A starts, START pauses (D-pad and A choose in the menu), BACK on the title screen ends the title.
//
// The music: "Cyberpunk Moonlight Sonata" by Joth (CC0, https://opengameart.org/content/cyberpunk-moonlight-sonata).

#include <SDL3/SDL.h>
#include <SDL3/SDL_mixer.h>
#include <SDL3/SDL_ttf.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <xodk.hpp>
#include <random>
#include <string>
#include <vector>

namespace {

namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

// The game is drawn in these units, and SDL scales them to any video mode.
constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr double STEP_SECONDS = 1.0 / 60.0;
constexpr float PLAYER_Y = 430.0f;
constexpr float PLAYER_SPEED = 360.0f;  // units a second at full stick
constexpr int STARTING_LIVES = 3;
constexpr const char *MUSIC_PATH = "D:\\music\\cyberpunk_moonlight_sonata.ogg";
const std::vector<std::string> PAUSE_CHOICES = {"Resume", "Restart", "Quit to title"};

// The font, built into the XBE (Roboto, OFL-1.1, THIRD_PARTY.md).
constexpr unsigned char FONT[] = {
#embed "assets/Roboto-Regular.ttf"
};

// --- Sprites

// A sprite's pixels from a function of the position, u and v from -1 to 1 across it.
template <typename PixelFunction>
SDL_Texture *MakeSprite(SDL_Renderer *renderer, int width, int height, PixelFunction pixelAt)
{
    SDL_Surface *surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (surface == nullptr)
        return nullptr;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width) * 2.0f - 1.0f;
            float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height) * 2.0f - 1.0f;
            SDL_Color colour = pixelAt(u, v);
            SDL_WriteSurfacePixel(surface, x, y, colour.r, colour.g, colour.b, colour.a);
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    return texture;
}

Uint8 Channel(float value)
{
    return static_cast<Uint8>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
}

struct Sprites {
    SDL_Texture *player;
    SDL_Texture *gem;
    SDL_Texture *rock;
};

Sprites MakeSprites(SDL_Renderer *renderer)
{
    Sprites sprites{};
    // A cyan capsule, lit from above.
    sprites.player = MakeSprite(renderer, 64, 20, [](float u, float v) {
        float edge = std::hypot(std::max(std::abs(u) * 3.2f - 2.2f, 0.0f), v);
        float light = 1.0f - 0.5f * (v + 1.0f);
        return SDL_Color{Channel(0.2f * light), Channel(0.6f + 0.4f * light), Channel(0.9f), Channel((1.0f - edge) * 8.0f)};
    });
    // A yellow diamond with a white glint.
    sprites.gem = MakeSprite(renderer, 22, 22, [](float u, float v) {
        float edge = std::abs(u) + std::abs(v);
        float glint = std::max(0.0f, 1.0f - std::hypot(u + 0.3f, v + 0.3f) * 3.0f);
        return SDL_Color{Channel(1.0f), Channel(0.8f + glint), Channel(0.2f + glint), Channel((1.0f - edge) * 10.0f)};
    });
    // A grey-brown lumpy rock: a circle whose radius wobbles with the angle.
    sprites.rock = MakeSprite(renderer, 28, 28, [](float u, float v) {
        float radius = 0.85f + 0.1f * std::sin(std::atan2(v, u) * 5.0f);
        float shade = 0.5f - 0.25f * v + 0.08f * std::sin(u * 17.0f) * std::cos(v * 13.0f);
        return SDL_Color{Channel(shade * 1.1f), Channel(shade * 0.95f), Channel(shade * 0.8f), Channel((radius - std::hypot(u, v)) * 12.0f)};
    });
    return sprites;
}

// --- Sounds

constexpr int SOUND_RATE = 22050;

// A sound effect synthesised from a function of time in seconds, as SDL_mixer audio.
template <typename SampleFunction>
MIX_Audio *MakeSound(MIX_Mixer *mixer, float seconds, SampleFunction sampleAt)
{
    std::vector<float> samples(static_cast<size_t>(seconds * SOUND_RATE));
    for (size_t index = 0; index < samples.size(); index++)
        samples[index] = sampleAt(static_cast<float>(index) / SOUND_RATE);
    SDL_AudioSpec spec{SDL_AUDIO_F32, 1, SOUND_RATE};
    return MIX_LoadRawAudio(mixer, samples.data(), samples.size() * sizeof(float), &spec);
}

struct Sounds {
    MIX_Mixer *mixer = nullptr;
    MIX_Audio *pickup = nullptr;
    MIX_Audio *hit = nullptr;
    MIX_Audio *start = nullptr;
    MIX_Audio *music = nullptr;
    MIX_Track *musicTrack = nullptr;
    std::string musicError;  // why there is no music, or empty
};

Sounds MakeSounds()
{
    Sounds sounds;
    sounds.mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (sounds.mixer == nullptr) {
        sounds.musicError = std::string("No sound: ") + SDL_GetError();
        return sounds;
    }
    constexpr float TAU = 2.0f * std::numbers::pi_v<float>;
    // Two quick rising notes.
    sounds.pickup = MakeSound(sounds.mixer, 0.15f, [TAU](float time) {
        float pitch = time < 0.06f ? 880.0f : 1320.0f;
        return 0.4f * std::sin(TAU * pitch * time) * (1.0f - time / 0.15f);
    });
    // A falling buzz with noise.
    std::minstd_rand noise(7);
    sounds.hit = MakeSound(sounds.mixer, 0.35f, [TAU, &noise](float time) {
        float buzz = std::sin(TAU * (220.0f - 300.0f * time) * time) > 0.0f ? 0.3f : -0.3f;
        float hiss = static_cast<float>(noise() % 2001) / 1000.0f - 1.0f;
        return (buzz + 0.3f * hiss) * (1.0f - time / 0.35f);
    });
    // An arpeggio up a major chord.
    sounds.start = MakeSound(sounds.mixer, 0.4f, [TAU](float time) {
        constexpr float NOTES[] = {523.25f, 659.25f, 783.99f, 1046.5f};
        float pitch = NOTES[std::min(3, static_cast<int>(time / 0.1f))];
        return 0.3f * std::sin(TAU * pitch * time) * (1.0f - std::fmod(time, 0.1f) / 0.12f);
    });
    // The music streams from the disc as it plays (predecode false), looping for ever.
    sounds.music = MIX_LoadAudio(sounds.mixer, MUSIC_PATH, false);
    sounds.musicTrack = sounds.music != nullptr ? MIX_CreateTrack(sounds.mixer) : nullptr;
    if (sounds.musicTrack == nullptr || !MIX_SetTrackAudio(sounds.musicTrack, sounds.music)) {
        sounds.musicError = std::string("No music: ") + SDL_GetError();
        return sounds;
    }
    MIX_SetTrackGain(sounds.musicTrack, 0.35f);
    SDL_PropertiesID options = SDL_CreateProperties();
    SDL_SetNumberProperty(options, MIX_PROP_PLAY_LOOPS_NUMBER, -1);
    MIX_PlayTrack(sounds.musicTrack, options);
    SDL_DestroyProperties(options);
    return sounds;
}

void Play(const Sounds &sounds, MIX_Audio *audio)
{
    if (audio != nullptr)
        MIX_PlayAudio(sounds.mixer, audio);
}

// --- The game

enum class Screen : uint8_t { TITLE, PLAYING, PAUSED, GAME_OVER };

// A gem or a rock on its way down.
struct Faller {
    float x;
    float y;
    float speed;
    bool isGem;
};

struct Game {
    Screen screen = Screen::TITLE;
    float playerX = WIDTH / 2.0f;
    std::vector<Faller> fallers;
    int score = 0;
    int best = 0;
    int lives = STARTING_LIVES;
    float spawnWait = 0.0f;   // seconds to the next faller
    float hurtFlash = 0.0f;   // seconds the screen still flashes red
    ui::MenuState pauseMenu;  // the pause menu's choice
    std::mt19937 random{static_cast<std::mt19937::result_type>(SDL_GetTicksNS())};
};

void StartPlaying(Game &game, const Sounds &sounds)
{
    game.screen = Screen::PLAYING;
    game.playerX = WIDTH / 2.0f;
    game.fallers.clear();
    game.score = 0;
    game.lives = STARTING_LIVES;
    game.spawnWait = 0.5f;
    Play(sounds, sounds.start);
}

// The stick's or the D-pad's left-right, -1 to 1.
float ReadSteering(SDL_Gamepad *gamepad)
{
    if (gamepad == nullptr)
        return 0.0f;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT))
        return -1.0f;
    if (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT))
        return 1.0f;
    float stick = static_cast<float>(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
    return std::abs(stick) < 0.25f ? 0.0f : std::clamp(stick, -1.0f, 1.0f);
}

// One fixed step of the world: the player moves, fallers spawn, fall and are caught or hit.
void Update(Game &game, const Sounds &sounds, SDL_Gamepad *gamepad, float seconds)
{
    game.hurtFlash = std::max(0.0f, game.hurtFlash - seconds);
    if (game.screen != Screen::PLAYING)
        return;
    game.playerX = std::clamp(game.playerX + ReadSteering(gamepad) * PLAYER_SPEED * seconds, 32.0f, WIDTH - 32.0f);

    // Faster and more often as the score grows.
    float difficulty = 1.0f + static_cast<float>(game.score) / 300.0f;
    game.spawnWait -= seconds;
    if (game.spawnWait <= 0.0f) {
        std::uniform_real_distribution<float> across(20.0f, WIDTH - 20.0f);
        std::uniform_real_distribution<float> speed(120.0f, 200.0f);
        game.fallers.push_back(Faller{across(game.random), -20.0f, speed(game.random) * difficulty, game.random() % 3 != 0});
        game.spawnWait = 0.7f / difficulty;
    }
    for (Faller &faller : game.fallers)
        faller.y += faller.speed * seconds;

    // Caught when it reaches the catcher's height within its width; gone below the screen.
    std::erase_if(game.fallers, [&game, &sounds](const Faller &faller) {
        bool caught = std::abs(faller.y - PLAYER_Y) < 16.0f && std::abs(faller.x - game.playerX) < 40.0f;
        if (caught && faller.isGem) {
            game.score += 10;
            Play(sounds, sounds.pickup);
        } else if (caught) {
            game.lives--;
            game.hurtFlash = 0.3f;
            Play(sounds, sounds.hit);
        }
        return caught || faller.y > HEIGHT + 20.0f;
    });
    if (game.lives <= 0) {
        game.best = std::max(game.best, game.score);
        game.screen = Screen::GAME_OVER;
    }
}

// A button pressed, by screen; false when the title should end.
bool OnButton(Game &game, const Sounds &sounds, Uint8 button)
{
    switch (game.screen) {
    case Screen::TITLE:
        if (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START)
            StartPlaying(game, sounds);
        return button != SDL_GAMEPAD_BUTTON_BACK;
    case Screen::PLAYING:
        if (button == SDL_GAMEPAD_BUTTON_START) {
            game.screen = Screen::PAUSED;
            game.pauseMenu.selected = 0;
            MIX_PauseTrack(sounds.musicTrack);
        }
        return true;
    case Screen::PAUSED: {
        int count = static_cast<int>(PAUSE_CHOICES.size());
        int &choice = game.pauseMenu.selected;
        if (button == SDL_GAMEPAD_BUTTON_DPAD_UP)
            choice = (choice + count - 1) % count;
        else if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN)
            choice = (choice + 1) % count;
        bool chosen = button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START;
        if (chosen || button == SDL_GAMEPAD_BUTTON_EAST)
            MIX_ResumeTrack(sounds.musicTrack);
        if (button == SDL_GAMEPAD_BUTTON_EAST || (chosen && choice == 0))
            game.screen = Screen::PLAYING;
        else if (chosen && choice == 1)
            StartPlaying(game, sounds);
        else if (chosen && choice == 2)
            game.screen = Screen::TITLE;
        return true;
    }
    case Screen::GAME_OVER:
        if (button == SDL_GAMEPAD_BUTTON_SOUTH)
            StartPlaying(game, sounds);
        else if (button == SDL_GAMEPAD_BUTTON_EAST)
            game.screen = Screen::TITLE;
        return true;
    }
    return true;
}

// --- Drawing

// Text through one reused TTF_Text per font size.
struct Writer {
    TTF_Text *small;
    TTF_Text *large;

    void Draw(bool big, float x, float y, const std::string &line, SDL_Color colour, bool centred = false) const
    {
        TTF_Text *text = big ? large : small;
        TTF_SetTextString(text, line.c_str(), 0);
        TTF_SetTextColor(text, colour.r, colour.g, colour.b, colour.a);
        int width = 0;
        TTF_GetTextSize(text, &width, nullptr);
        TTF_DrawRendererText(text, centred ? x - static_cast<float>(width) / 2.0f : x, y);
    }
};

constexpr SDL_Color WHITE{255, 255, 255, 255};
constexpr SDL_Color GREY{160, 170, 200, 255};
constexpr SDL_Color YELLOW{255, 220, 90, 255};

void DrawSprite(SDL_Renderer *renderer, SDL_Texture *sprite, float centreX, float centreY)
{
    float width = 0.0f;
    float height = 0.0f;
    SDL_GetTextureSize(sprite, &width, &height);
    SDL_FRect where{centreX - width / 2.0f, centreY - height / 2.0f, width, height};
    SDL_RenderTexture(renderer, sprite, nullptr, &where);
}

// A row of hints centred across the screen at y.
void DrawCentredHints(float y, const std::vector<ui::Hint> &hints)
{
    ui::DrawHints((ui::GetScreenArea().w - ui::MeasureHints(hints)) / 2, y, hints);
}

void DrawWorld(SDL_Renderer *renderer, const Sprites &sprites, const Game &game)
{
    for (const Faller &faller : game.fallers)
        DrawSprite(renderer, faller.isGem ? sprites.gem : sprites.rock, faller.x, faller.y);
    DrawSprite(renderer, sprites.player, game.playerX, PLAYER_Y);
}

void Draw(SDL_Renderer *renderer, const Sprites &sprites, const Writer &writer, const Game &game, const Sounds &sounds)
{
    Uint8 red = static_cast<Uint8>(16 + 160 * game.hurtFlash / 0.3f);
    SDL_SetRenderDrawColor(renderer, red, 18, 40, 255);
    SDL_RenderClear(renderer);
    constexpr float MIDDLE = WIDTH / 2.0f;
    switch (game.screen) {
    case Screen::TITLE:
        writer.Draw(true, MIDDLE, 140, "SDL GAME", YELLOW, true);
        writer.Draw(false, MIDDLE, 210, "Catch the gems, dodge the rocks", WHITE, true);
        if (game.best > 0)
            writer.Draw(false, MIDDLE, 290, "Best: " + std::to_string(game.best), GREY, true);
        writer.Draw(false, MIDDLE, 440, sounds.musicError, GREY, true);
        break;
    case Screen::PLAYING:
    case Screen::PAUSED:
        DrawWorld(renderer, sprites, game);
        writer.Draw(false, 16, 10, "Score " + std::to_string(game.score), WHITE);
        writer.Draw(false, WIDTH - 100, 10, "Lives " + std::to_string(game.lives), WHITE);
        if (game.screen == Screen::PAUSED) {
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 160);
            SDL_RenderFillRect(renderer, nullptr);
            writer.Draw(true, MIDDLE, 140, "PAUSED", WHITE, true);
        }
        break;
    case Screen::GAME_OVER:
        writer.Draw(true, MIDDLE, 140, "GAME OVER", YELLOW, true);
        writer.Draw(false, MIDDLE, 220, "Score " + std::to_string(game.score) + "    Best " + std::to_string(game.best), WHITE, true);
        break;
    }

    // XODK UI's widgets over the frame: the buttons and the pause menu. SDL's renderer holds its draws until it
    // presents, so they go first.
    SDL_FlushRenderer(renderer);
    ui::BeginFrame();
    if (game.screen == Screen::TITLE)
        DrawCentredHints(250, {{ui::GamepadGlyph(Button::A), "START"}, {ui::GamepadGlyph(Button::BACK), "END"}});
    else if (game.screen == Screen::PAUSED)
        ui::DrawMenu(ui::Rect{0, 210, WIDTH, 3 * 46 + 2 * 23}, PAUSE_CHOICES, game.pauseMenu);
    else if (game.screen == Screen::GAME_OVER)
        DrawCentredHints(260, {{ui::GamepadGlyph(Button::A), "PLAY AGAIN"}, {ui::GamepadGlyph(Button::B), "TITLE SCREEN"}});
    ui::EndFrame();
    SDL_RenderPresent(renderer);
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("sdl_game: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SDL Game", message.c_str(), nullptr) &&
        xodk::graphics::video::SetMode(WIDTH, HEIGHT, 32, xodk::graphics::video::DEFAULT_REFRESH_HZ)) {
        xodk::debug::screen::Print("%s\n", message.c_str());
        SDL_Delay(10000);
    }
    SDL_Quit();
    return 1;
}

}  // namespace

int main()
{
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO) || !TTF_Init() || !MIX_Init())
        return Fail("SDL_Init");
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("SDL Game", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
    SDL_SetRenderLogicalPresentation(renderer, WIDTH, HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    Sprites sprites = MakeSprites(renderer);
    if (sprites.player == nullptr || sprites.gem == nullptr || sprites.rock == nullptr)
        return Fail("Sprites");
    TTF_TextEngine *engine = TTF_CreateRendererTextEngine(renderer);
    TTF_Font *smallFont = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 20.0f);
    TTF_Font *largeFont = TTF_OpenFontIO(SDL_IOFromConstMem(FONT, sizeof(FONT)), true, 56.0f);
    if (engine == nullptr || smallFont == nullptr || largeFont == nullptr)
        return Fail("Font");
    Writer writer{TTF_CreateText(engine, smallFont, "", 0), TTF_CreateText(engine, largeFont, "", 0)};
    // The buttons and the pause menu are XODK UI's widgets over SDL's frame.
    if (!ui::OpenOverlay())
        SDL_Log("sdl_game: the widgets did not open");
    Sounds sounds = MakeSounds();

    Game game;
    SDL_Gamepad *gamepad = nullptr;
    double unsimulated = 0.0;
    Uint64 previous = SDL_GetTicksNS();
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED && gamepad == nullptr)
                gamepad = SDL_OpenGamepad(event.gdevice.which);
            else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                running = OnButton(game, sounds, event.gbutton.button) && running;
        }
        // The world advances in fixed steps for the time that passed (at most a quarter second after a stall).
        Uint64 now = SDL_GetTicksNS();
        unsimulated = std::min(unsimulated + static_cast<double>(now - previous) / SDL_NS_PER_SECOND, 0.25);
        previous = now;
        while (unsimulated >= STEP_SECONDS) {
            Update(game, sounds, gamepad, static_cast<float>(STEP_SECONDS));
            unsimulated -= STEP_SECONDS;
        }
        Draw(renderer, sprites, writer, game, sounds);
    }
    ui::Close();
    MIX_DestroyMixer(sounds.mixer);
    MIX_Quit();
    TTF_Quit();
    SDL_Quit();
    return 0;
}
