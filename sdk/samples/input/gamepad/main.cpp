// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Gamepad: every controller on the four ports, read through SDL's gamepad API, with XODK's XID driver
// (xodk::input::xid) for what SDL does not show. Each port has a pad drawn with SDL's 2D renderer that lights up as it
// is used: the analog A, B, X, Y, black and white buttons glow with their pressure (joystick axes 6 to 11, beside SDL's
// six gamepad axes), the sticks show their position and the dead zone that is cut away, the triggers fill their bars
// and drive the two rumble motors (left trigger, left motor). Under the pad: the controller's XID type (Duke,
// Controller S, wheel, arcade stick, DVD remote, Steel Battalion), its USB IDs, and its last raw input report as XID
// sent it. Devices SDL has no gamepad mapping for (the DVD remote, the Steel Battalion controller) show their joystick
// buttons and axes instead. Plug controllers in and out at any time. BACK and START together end the title. The ports'
// panels, the bars and the heading are XODK UI's widgets (ui::OpenOverlay), drawn first, with the pads over them.

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <xodk.hpp>
#include <string>

using namespace xodk::input;

namespace {

namespace ui = xodk::ui;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr int PORTS = 4;
constexpr float PANEL_WIDTH = WIDTH / 2.0f;
// The heading's row at the top (as tall as a hint), then the ports' panels in two rows.
constexpr float HEADING_HEIGHT = 18.0f;
constexpr float PANEL_HEIGHT = (HEIGHT - HEADING_HEIGHT) / 2.0f;
constexpr float LINE = 10.0f;

// The dead zones of PC XInput's documentation (XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE and its right twin): a stick at
// rest rarely reads exactly 0.
constexpr float LEFT_STICK_DEAD_ZONE = 7849.0f / 32767.0f;
constexpr float RIGHT_STICK_DEAD_ZONE = 8689.0f / 32767.0f;
// The analog buttons' pressures follow SDL's six gamepad axes on the joystick (src/engines/sdl3/joystick).
constexpr int FIRST_PRESSURE_AXIS = SDL_GAMEPAD_AXIS_COUNT;
// How long one rumble request lasts; the title sends a new one every frame while a trigger is held.
constexpr Uint32 RUMBLE_MILLISECONDS = 200;

// One controller port: the device SDL opened on it, if any.
struct Port {
    SDL_JoystickID id = 0;
    SDL_Joystick *joystick = nullptr;
    SDL_Gamepad *gamepad = nullptr;  // null for a joystick without a gamepad mapping
    Uint16 rumbleLeft = 0;
    Uint16 rumbleRight = 0;
};

Port ports[PORTS];

// --- Shapes

void FillRectangle(SDL_Renderer *renderer, float x, float y, float width, float height)
{
    SDL_FRect rectangle{x, y, width, height};
    SDL_RenderFillRect(renderer, &rectangle);
}

// A filled circle as a fan of triangles, in the colour set with SDL_SetRenderDrawColor.
void FillCircle(SDL_Renderer *renderer, float centreX, float centreY, float radius)
{
    constexpr int SEGMENTS = 20;
    SDL_Vertex vertices[SEGMENTS * 3];
    Uint8 red;
    Uint8 green;
    Uint8 blue;
    Uint8 alpha;
    SDL_GetRenderDrawColor(renderer, &red, &green, &blue, &alpha);
    SDL_FColor colour{red / 255.0f, green / 255.0f, blue / 255.0f, alpha / 255.0f};
    for (int segment = 0; segment < SEGMENTS; segment++) {
        float from = 2.0f * std::numbers::pi_v<float> * static_cast<float>(segment) / SEGMENTS;
        float to = 2.0f * std::numbers::pi_v<float> * static_cast<float>(segment + 1) / SEGMENTS;
        vertices[segment * 3] = SDL_Vertex{{centreX, centreY}, colour, {}};
        vertices[segment * 3 + 1] = SDL_Vertex{{centreX + radius * std::cos(from), centreY + radius * std::sin(from)}, colour, {}};
        vertices[segment * 3 + 2] = SDL_Vertex{{centreX + radius * std::cos(to), centreY + radius * std::sin(to)}, colour, {}};
    }
    SDL_RenderGeometry(renderer, nullptr, vertices, SEGMENTS * 3, nullptr, 0);
}

// Grey when amount is 0, bright yellow when it is 1.
void SetLitColour(SDL_Renderer *renderer, float amount)
{
    auto mix = [amount](int from, int to) {
        return static_cast<Uint8>(static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * amount);
    };
    SDL_SetRenderDrawColor(renderer, mix(70, 255), mix(70, 230), mix(80, 40), 255);
}

void Text(SDL_Renderer *renderer, float x, float y, const std::string &text)
{
    SDL_RenderDebugText(renderer, x, y, text.c_str());
}

// --- Reading a gamepad

// A pressure axis (-32768 to 32767) as 0 to 1.
float Pressure(SDL_Joystick *joystick, int axis)
{
    return (static_cast<float>(SDL_GetJoystickAxis(joystick, axis)) + 32768.0f) / 65535.0f;
}

float Trigger(SDL_Gamepad *gamepad, SDL_GamepadAxis axis)
{
    return static_cast<float>(SDL_GetGamepadAxis(gamepad, axis)) / 32767.0f;
}

// A stick's position, -1 to 1 on each axis, and the same with its dead zone cut away: inside the dead zone it is 0,
// outside it the rest of the travel is spread over 0 to 1 again, so small moves are not lost.
struct Stick {
    float x;
    float y;
    float liveX;
    float liveY;
};

Stick ReadStick(SDL_Gamepad *gamepad, SDL_GamepadAxis xAxis, SDL_GamepadAxis yAxis, float deadZone)
{
    Stick stick{};
    stick.x = std::max(-1.0f, static_cast<float>(SDL_GetGamepadAxis(gamepad, xAxis)) / 32767.0f);
    stick.y = std::max(-1.0f, static_cast<float>(SDL_GetGamepadAxis(gamepad, yAxis)) / 32767.0f);
    float length = std::hypot(stick.x, stick.y);
    if (length > deadZone) {
        float live = std::min((length - deadZone) / (1.0f - deadZone), 1.0f);
        stick.liveX = stick.x / length * live;
        stick.liveY = stick.y / length * live;
    }
    return stick;
}

// Each trigger runs the motor on its side; the request is sent again while the values change or a motor runs.
void UpdateRumble(Port &port)
{
    auto left = static_cast<Uint16>(Trigger(port.gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) * 65535.0f);
    auto right = static_cast<Uint16>(Trigger(port.gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) * 65535.0f);
    if (left == port.rumbleLeft && right == port.rumbleRight && left == 0 && right == 0)
        return;
    SDL_RumbleGamepad(port.gamepad, left, right, RUMBLE_MILLISECONDS);
    port.rumbleLeft = left;
    port.rumbleRight = right;
}

// --- What XID says

// The XID device on a port (1 to 4), or null.
xid::Device *FindXidDevice(int portNumber)
{
    for (xid::Device *device = xid::FirstDevice(); device != nullptr; device = xid::NextDevice(device)) {
        if (xid::GetPort(device) == portNumber)
            return device;
    }
    return nullptr;
}

const char *DescribeType(xid::DeviceType type)
{
    switch (type) {
    case xid::DeviceType::DUKE:
        return "Duke";
    case xid::DeviceType::CONTROLLER_S:
        return "Controller S";
    case xid::DeviceType::WHEEL:
        return "Wheel";
    case xid::DeviceType::ARCADE_STICK:
        return "Arcade stick";
    case xid::DeviceType::DVD_REMOTE:
        return "DVD remote";
    case xid::DeviceType::STEEL_BATTALION:
        return "Steel Battalion";
    default:
        return "Unknown XID type";
    }
}

// The XID type, the USB IDs and the last raw input report (peeked, so SDL's driver still takes it).
void DrawXidDetails(SDL_Renderer *renderer, float x, float y, int portNumber)
{
    xid::Device *device = FindXidDevice(portNumber);
    SDL_SetRenderDrawColor(renderer, 150, 200, 255, 255);
    if (device == nullptr) {
        Text(renderer, x, y, "XID: no device on this port");
        return;
    }
    char line[64];
    SDL_snprintf(line, sizeof(line), "XID %s (%04X) USB %04X:%04X", DescribeType(xid::GetType(device)),
                 static_cast<unsigned>(xid::GetType(device)), xid::GetVendorId(device), xid::GetProductId(device));
    Text(renderer, x, y, line);
    uint8_t report[xid::MAX_REPORT_BYTES] = {};
    size_t length = xid::PeekReport(device, report, sizeof(report));
    for (size_t row = 0; row * 10 < length && row < 2; row++) {
        std::string bytes = row == 0 ? "raw " : "    ";
        for (size_t index = row * 10; index < std::min(length, row * 10 + 10); index++) {
            char hex[4];
            SDL_snprintf(hex, sizeof(hex), "%02X ", report[index]);
            bytes += hex;
        }
        Text(renderer, x, y + LINE * static_cast<float>(row + 1), bytes);
    }
}

// --- Drawing a port

// A stick: its travel, the dead zone (darker), the raw position (small dot) and the live one (large dot).
void DrawStick(SDL_Renderer *renderer, float centreX, float centreY, const Stick &stick, float deadZone, bool clicked)
{
    constexpr float RADIUS = 20.0f;
    SetLitColour(renderer, clicked ? 1.0f : 0.0f);
    FillCircle(renderer, centreX, centreY, RADIUS);
    SDL_SetRenderDrawColor(renderer, 40, 40, 50, 255);
    FillCircle(renderer, centreX, centreY, RADIUS * deadZone);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
    FillCircle(renderer, centreX + stick.x * RADIUS, centreY + stick.y * RADIUS, 2.0f);
    SDL_SetRenderDrawColor(renderer, 255, 120, 60, 255);
    FillCircle(renderer, centreX + stick.liveX * RADIUS, centreY + stick.liveY * RADIUS, 4.0f);
}

void DrawButton(SDL_Renderer *renderer, float x, float y, float radius, float pressure)
{
    SetLitColour(renderer, pressure);
    FillCircle(renderer, x, y, radius);
}

void DrawGamepad(SDL_Renderer *renderer, float x, float y, Port &port)
{
    SDL_Gamepad *gamepad = port.gamepad;
    SDL_Joystick *joystick = port.joystick;
    SDL_SetRenderDrawColor(renderer, 40, 40, 50, 255);
    FillRectangle(renderer, x + 40, y + 46, 240, 100);
    FillRectangle(renderer, x + 50, y + 146, 60, 20);
    FillRectangle(renderer, x + 210, y + 146, 60, 20);

    Stick left = ReadStick(gamepad, SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, LEFT_STICK_DEAD_ZONE);
    Stick right = ReadStick(gamepad, SDL_GAMEPAD_AXIS_RIGHTX, SDL_GAMEPAD_AXIS_RIGHTY, RIGHT_STICK_DEAD_ZONE);
    DrawStick(renderer, x + 80, y + 80, left, LEFT_STICK_DEAD_ZONE, SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_STICK));
    DrawStick(renderer, x + 200, y + 125, right, RIGHT_STICK_DEAD_ZONE, SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_STICK));

    // The D-pad: digital.
    auto lit = [gamepad](SDL_GamepadButton button) {
        return SDL_GetGamepadButton(gamepad, button) ? 1.0f : 0.0f;
    };
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_DPAD_UP));
    FillRectangle(renderer, x + 113, y + 103, 12, 12);
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_DPAD_DOWN));
    FillRectangle(renderer, x + 113, y + 127, 12, 12);
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    FillRectangle(renderer, x + 101, y + 115, 12, 12);
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_DPAD_RIGHT));
    FillRectangle(renderer, x + 125, y + 115, 12, 12);
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_BACK));
    FillRectangle(renderer, x + 140, y + 70, 14, 8);
    SetLitColour(renderer, lit(SDL_GAMEPAD_BUTTON_START));
    FillRectangle(renderer, x + 166, y + 70, 14, 8);

    // The analog buttons, by pressure: A, B, X, Y, black, white.
    DrawButton(renderer, x + 240, y + 92, 8, Pressure(joystick, FIRST_PRESSURE_AXIS + 0));
    DrawButton(renderer, x + 258, y + 76, 8, Pressure(joystick, FIRST_PRESSURE_AXIS + 1));
    DrawButton(renderer, x + 222, y + 76, 8, Pressure(joystick, FIRST_PRESSURE_AXIS + 2));
    DrawButton(renderer, x + 240, y + 60, 8, Pressure(joystick, FIRST_PRESSURE_AXIS + 3));
    DrawButton(renderer, x + 266, y + 104, 5, Pressure(joystick, FIRST_PRESSURE_AXIS + 4));
    DrawButton(renderer, x + 250, y + 114, 5, Pressure(joystick, FIRST_PRESSURE_AXIS + 5));
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderDebugText(renderer, x + 237, y + 89, "A");
    SDL_RenderDebugText(renderer, x + 255, y + 73, "B");
    SDL_RenderDebugText(renderer, x + 219, y + 73, "X");
    SDL_RenderDebugText(renderer, x + 237, y + 57, "Y");

    char line[64];
    SDL_SetRenderDrawColor(renderer, 220, 220, 220, 255);
    SDL_snprintf(line, sizeof(line), "Left  %+.2f %+.2f  live %+.2f %+.2f", left.x, left.y, left.liveX, left.liveY);
    Text(renderer, x + 6, y + 170, line);
    SDL_snprintf(line, sizeof(line), "Right %+.2f %+.2f  live %+.2f %+.2f", right.x, right.y, right.liveX, right.liveY);
    Text(renderer, x + 6, y + 170 + LINE, line);
    SDL_snprintf(line, sizeof(line), "A%3.0f B%3.0f X%3.0f Y%3.0f  rumble%4.0f%%%4.0f%%", Pressure(joystick, FIRST_PRESSURE_AXIS) * 255,
                 Pressure(joystick, FIRST_PRESSURE_AXIS + 1) * 255, Pressure(joystick, FIRST_PRESSURE_AXIS + 2) * 255,
                 Pressure(joystick, FIRST_PRESSURE_AXIS + 3) * 255, port.rumbleLeft / 655.35f, port.rumbleRight / 655.35f);
    Text(renderer, x + 6, y + 170 + 2 * LINE, line);
}

// A joystick SDL has no gamepad mapping for: a square per button (its bars are widgets, DrawPortWidgets).
void DrawJoystick(SDL_Renderer *renderer, float x, float y, SDL_Joystick *joystick)
{
    int buttons = SDL_GetNumJoystickButtons(joystick);
    for (int button = 0; button < buttons; button++) {
        SetLitColour(renderer, SDL_GetJoystickButton(joystick, button) ? 1.0f : 0.0f);
        FillRectangle(renderer, x + 10 + static_cast<float>(button % 20) * 15, y + 36 + static_cast<float>(button / 20) * 15, 12, 12);
    }
    int axes = SDL_GetNumJoystickAxes(joystick);
    char line[64];
    SDL_SetRenderDrawColor(renderer, 220, 220, 220, 255);
    SDL_snprintf(line, sizeof(line), "Joystick: %d buttons, %d axes", buttons, axes);
    Text(renderer, x + 6, y + 190, line);
}

// A port's panel's top left corner.
SDL_FPoint PortCorner(int index)
{
    return SDL_FPoint{static_cast<float>(index % 2) * PANEL_WIDTH, HEADING_HEIGHT + static_cast<float>(index / 2) * PANEL_HEIGHT};
}

// A port's XODK UI widgets, drawn under its pad: the panel with the port's name, and the bars (a gamepad's triggers, a
// joystick's axes).
void DrawPortWidgets(int index)
{
    SDL_FPoint corner = PortCorner(index);
    float x = corner.x;
    float y = corner.y;
    Port &port = ports[index];
    ui::DrawPanel(ui::Rect{x + 2, y + 2, PANEL_WIDTH - 4, PANEL_HEIGHT - 4});
    char title[80];
    const char *name = port.joystick != nullptr ? SDL_GetJoystickName(port.joystick) : "empty";
    SDL_snprintf(title, sizeof(title), "Port %d: %s", index + 1, name);
    ui::DrawTextAsWritten(x + 8, y + 8, title, ui::GetTheme().accentPale);
    if (port.gamepad != nullptr) {
        ui::DrawProgressBar(ui::Rect{x + 50, y + 34, 60, 8}, Trigger(port.gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        ui::DrawProgressBar(ui::Rect{x + 210, y + 34, 60, 8}, Trigger(port.gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    } else if (port.joystick != nullptr) {
        int axes = SDL_GetNumJoystickAxes(port.joystick);
        for (int axis = 0; axis < axes; axis++) {
            float position = (static_cast<float>(SDL_GetJoystickAxis(port.joystick, axis)) + 32768.0f) / 65535.0f;
            ui::DrawProgressBar(ui::Rect{x + 10, y + 90 + static_cast<float>(axis) * 9, 300, 6}, position);
        }
    }
}

// A port's pad drawn with SDL's renderer, over its widgets.
void DrawPort(SDL_Renderer *renderer, int index)
{
    SDL_FPoint corner = PortCorner(index);
    float x = corner.x;
    float y = corner.y;
    Port &port = ports[index];
    if (port.joystick == nullptr)
        return;
    if (port.gamepad != nullptr)
        DrawGamepad(renderer, x, y, port);
    else
        DrawJoystick(renderer, x, y, port.joystick);
    DrawXidDetails(renderer, x + 6, y + 170 + 3 * LINE + 2, index + 1);
}

// --- Hot-plug

// The port a new device goes to: its controller port, or the first free one when SDL cannot tell.
int PortFor(SDL_JoystickID id)
{
    int playerIndex = SDL_GetJoystickPlayerIndexForID(id);
    if (playerIndex >= 0 && playerIndex < PORTS && ports[playerIndex].joystick == nullptr)
        return playerIndex;
    for (int index = 0; index < PORTS; index++) {
        if (ports[index].joystick == nullptr)
            return index;
    }
    return -1;
}

void Open(SDL_JoystickID id)
{
    for (const Port &port : ports) {
        if (port.id == id)
            return;
    }
    int index = PortFor(id);
    if (index < 0)
        return;
    Port &port = ports[index];
    if (SDL_IsGamepad(id)) {
        port.gamepad = SDL_OpenGamepad(id);
        port.joystick = port.gamepad != nullptr ? SDL_GetGamepadJoystick(port.gamepad) : nullptr;
    } else {
        port.joystick = SDL_OpenJoystick(id);
    }
    if (port.joystick != nullptr)
        port.id = id;
    else
        SDL_Log("gamepad: could not open device %u: %s", static_cast<unsigned>(id), SDL_GetError());
}

void Close(SDL_JoystickID id)
{
    for (Port &port : ports) {
        if (port.joystick == nullptr || port.id != id)
            continue;
        if (port.gamepad != nullptr)
            SDL_CloseGamepad(port.gamepad);
        else
            SDL_CloseJoystick(port.joystick);
        port = Port{};
    }
}

// BACK and START held together on any gamepad.
bool EndRequested()
{
    for (const Port &port : ports) {
        if (port.gamepad != nullptr && SDL_GetGamepadButton(port.gamepad, SDL_GAMEPAD_BUTTON_BACK) &&
            SDL_GetGamepadButton(port.gamepad, SDL_GAMEPAD_BUTTON_START))
            return true;
    }
    return false;
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("gamepad: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Gamepad", message.c_str(), nullptr) &&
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
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        return Fail("SDL_Init");
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Gamepad", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
    // The ports' panels, the bars and the heading are XODK UI's widgets, drawn into SDL's frame.
    if (!ui::OpenOverlay())
        SDL_Log("gamepad: the widgets did not open");

    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_JOYSTICK_ADDED)
                Open(event.jdevice.which);
            else if (event.type == SDL_EVENT_JOYSTICK_REMOVED)
                Close(event.jdevice.which);
        }
        if (EndRequested())
            running = false;

        for (int index = 0; index < PORTS; index++) {
            if (ports[index].gamepad != nullptr)
                UpdateRumble(ports[index]);
        }

        // The widgets first, so the pads drawn with SDL's renderer go over their panels: SDL's clear goes out before
        // them (SDL_FlushRenderer), and SDL sends its own state again for the pads after them.
        SDL_SetRenderDrawColor(renderer, 18, 22, 40, 255);
        SDL_RenderClear(renderer);
        SDL_FlushRenderer(renderer);
        ui::BeginFrame();
        ui::DrawText(8, 5, "XODK gamepad", ui::GetTheme().accentPale);
        ui::DrawHints(120, 0, {{ui::PillGlyph("LT RT"), "RUMBLE"}, {ui::PillGlyph("BACK + START"), "END"}});
        for (int index = 0; index < PORTS; index++)
            DrawPortWidgets(index);
        ui::EndFrame();
        for (int index = 0; index < PORTS; index++)
            DrawPort(renderer, index);
        SDL_RenderPresent(renderer);
    }
    for (Port &port : ports)
        Close(port.id);
    ui::Close();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
