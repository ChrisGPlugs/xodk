// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// LAN: consoles on one network find each other and talk, as system link does, with UDP broadcasts through
// xodk::network. Each console says hello to the whole LAN once a second; every console that hears it answers the sender
// directly, echoing the time in the hello, so the sender learns the round trip (the ping). The list shows who is
// there, by name and address, with their ping; a console silent for five seconds leaves it. A, B, X and Y send a short
// message to everyone, shown in each console's log. Alone on the network it shows "waiting for others".
//
// The network starts with the dashboard's settings (DHCP waits up to 10 seconds). Every packet is one line of text:
//     XODKLAN|HELLO|<sender ID>|<name>|<sender's time in ms>
//     XODKLAN|REPLY|<sender ID>|<name>|<the hello's time, echoed>
//     XODKLAN|SAY|<sender ID>|<name>|<message>
// BACK ends the title. The list, the messages and the buttons are XODK UI's widgets drawn over SDL's frame
// (ui::OpenOverlay).

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <deque>
#include <xodk.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace xodk;

namespace {

namespace ui = xodk::ui;
using xodk::input::gamepad::Button;

constexpr int WIDTH = 640;
constexpr int HEIGHT = 480;
constexpr uint16_t LAN_PORT = 47800;
constexpr network::Ipv4Address EVERYONE{{255, 255, 255, 255}};
constexpr Uint64 HELLO_INTERVAL_MS = 1000;
constexpr Uint64 PEER_TIMEOUT_MS = 5000;
constexpr size_t LOG_LINES = 8;
// What A, B, X and Y send (indexed by SDL's gamepad button).
constexpr const char *MESSAGES[] = {"Hello!", "Ready?", "Go!", "Good game"};
// The layout in logical units (ui::GetScreenArea): who is there, the messages under it, the buttons along the bottom.
constexpr float MARGIN = 24;
constexpr float PEERS_TOP = 72;
constexpr float PEERS_HEIGHT = 176;
constexpr float MESSAGES_TOP = 258;
constexpr float MESSAGES_HEIGHT = 156;
constexpr float ROW_HEIGHT = 18;
constexpr float ADDRESS_COLUMN = 140;
constexpr float LOG_LINE_HEIGHT = 15;
constexpr float HINTS_FROM_BOTTOM = 32;

// --- Packets

struct Packet {
    std::string kind;
    uint32_t senderId = 0;
    std::string name;
    std::string value;
};

std::string Encode(const char *kind, uint32_t senderId, const std::string &name, const std::string &value)
{
    return std::string("XODKLAN|") + kind + "|" + std::to_string(senderId) + "|" + name + "|" + value;
}

// The packet's fields, or false when it is not one of ours.
bool Decode(std::string_view text, Packet *packet)
{
    std::vector<std::string_view> fields;
    while (fields.size() < 4) {
        size_t bar = text.find('|');
        if (bar == std::string_view::npos)
            return false;
        fields.push_back(text.substr(0, bar));
        text.remove_prefix(bar + 1);
    }
    if (fields[0] != "XODKLAN")
        return false;
    packet->kind = fields[1];
    packet->senderId = static_cast<uint32_t>(SDL_strtoul(std::string(fields[2]).c_str(), nullptr, 10));
    packet->name = fields[3];
    packet->value = text;
    return true;
}

// --- The LAN

// Another console heard on the LAN.
struct Peer {
    uint32_t id;
    std::string name;
    network::Ipv4Address address;
    Uint64 lastHeardMs;
    int pingMs;  // -1 until a reply came
};

struct Lan {
    network::UdpSocket socket;
    uint32_t ownId = 0;
    std::string ownName;
    std::string status;
    std::vector<Peer> peers;
    std::deque<std::string> log;
    Uint64 nextHelloMs = 0;
};

void Send(Lan &lan, network::Ipv4Address to, const std::string &text)
{
    network::Result sent = network::SendTo(lan.socket, network::Endpoint{to, LAN_PORT}, std::as_bytes(std::span(text)));
    if (sent != network::Result::SUCCESS)
        lan.status = std::string("Send failed: ") + network::DescribeResult(sent);
}

void AddLog(Lan &lan, const std::string &line)
{
    lan.log.push_back(line);
    if (lan.log.size() > LOG_LINES)
        lan.log.pop_front();
}

Peer &FindOrAddPeer(Lan &lan, const Packet &packet, network::Ipv4Address address)
{
    for (Peer &peer : lan.peers) {
        if (peer.id == packet.senderId)
            return peer;
    }
    AddLog(lan, packet.name + " joined from " + network::FormatAddress(address));
    return lan.peers.emplace_back(Peer{packet.senderId, packet.name, address, 0, -1});
}

void Handle(Lan &lan, const Packet &packet, network::Ipv4Address from)
{
    if (packet.senderId == lan.ownId)
        return;  // our own broadcast, heard back
    Uint64 now = SDL_GetTicks();
    Peer &peer = FindOrAddPeer(lan, packet, from);
    peer.lastHeardMs = now;
    peer.address = from;
    if (packet.kind == "HELLO")
        Send(lan, from, Encode("REPLY", lan.ownId, lan.ownName, packet.value));
    else if (packet.kind == "REPLY")
        peer.pingMs = static_cast<int>(now - SDL_strtoull(packet.value.c_str(), nullptr, 10));
    else if (packet.kind == "SAY")
        AddLog(lan, peer.name + ": " + packet.value);
}

// Takes every datagram that has arrived, without waiting.
void Receive(Lan &lan)
{
    std::array<std::byte, 512> buffer;
    for (;;) {
        size_t received = 0;
        network::Endpoint from{};
        network::Result result = network::ReceiveFrom(lan.socket, buffer, &received, &from, std::chrono::milliseconds(0));
        if (result != network::Result::SUCCESS)
            return;
        Packet packet;
        if (Decode(std::string_view(reinterpret_cast<const char *>(buffer.data()), received), &packet))
            Handle(lan, packet, from.address);
    }
}

// Says hello once a second and forgets the consoles that went quiet.
void Tick(Lan &lan)
{
    Uint64 now = SDL_GetTicks();
    if (now >= lan.nextHelloMs) {
        Send(lan, EVERYONE, Encode("HELLO", lan.ownId, lan.ownName, std::to_string(now)));
        lan.nextHelloMs = now + HELLO_INTERVAL_MS;
    }
    std::erase_if(lan.peers, [&lan, now](const Peer &peer) {
        bool gone = now - peer.lastHeardMs > PEER_TIMEOUT_MS;
        if (gone)
            AddLog(lan, peer.name + " left");
        return gone;
    });
}

// Starts the network and opens the LAN port; status says what went wrong, if anything.
bool Join(Lan &lan)
{
    network::InitializeResult started = network::Initialize(nullptr);
    if (started != network::InitializeResult::SUCCESS) {
        lan.status = std::string("No network: ") + network::DescribeInitializeResult(started);
        return false;
    }
    network::InterfaceAddresses addresses = network::GetAddresses();
    // The name and ID come from the network card's address, so they stay the same each run.
    const std::array<uint8_t, 6> &mac = addresses.macAddress;
    lan.ownId = static_cast<uint32_t>(mac[2]) << 24 | static_cast<uint32_t>(mac[3]) << 16 | static_cast<uint32_t>(mac[4]) << 8 | mac[5];
    char name[32];
    SDL_snprintf(name, sizeof(name), "Console %02X%02X", mac[4], mac[5]);
    lan.ownName = name;
    network::Result bound = network::Bind(lan.socket, LAN_PORT);
    if (bound != network::Result::SUCCESS) {
        lan.status = std::string("Port ") + std::to_string(LAN_PORT) + ": " + network::DescribeResult(bound);
        return false;
    }
    lan.status = "On the LAN as " + lan.ownName + " at " + network::FormatAddress(addresses.address);
    return true;
}

// --- The screen

// Who is there as a list (name, address, ping at the right), the messages in a panel under it, the buttons along the
// bottom: XODK UI's widgets over SDL's frame (ui::OpenOverlay).
void Draw(SDL_Renderer *renderer, const Lan &lan, bool joined, ui::ListState &peerList)
{
    SDL_SetRenderDrawColor(renderer, 12, 24, 36, 255);
    SDL_RenderClear(renderer);
    // SDL's renderer keeps its draws until it presents: its clear goes first, then the widgets.
    SDL_FlushRenderer(renderer);
    ui::BeginFrame();
    const ui::Theme &theme = ui::GetTheme();
    ui::Rect screen = ui::GetScreenArea();
    ui::DrawText(MARGIN, 20, "XODK LAN", theme.accentPale, 2);
    ui::DrawTextAsWritten(MARGIN, 46, ui::ShortenToWidth(lan.status, screen.w - 2 * MARGIN), theme.warning);

    ui::Panel peers = ui::DrawPanel(ui::Rect{MARGIN, PEERS_TOP, screen.w - 2 * MARGIN, PEERS_HEIGHT});
    ui::DrawPanelSection(peers, "Who's there");
    if (joined && lan.peers.empty()) {
        // Three dots that count up, so the screen shows it is still listening.
        std::string waiting = "waiting for others" + std::string(SDL_GetTicks() / 500 % 4, '.');
        ui::DrawText(peers.x + 8, peers.y + 4, waiting, theme.dimText);
    }
    int count = static_cast<int>(lan.peers.size());
    ui::ListView view = ui::BeginList(ui::Rect{peers.x, peers.y, peers.width, peers.bottom - peers.y}, count, ROW_HEIGHT, -1, peerList);
    for (int index = 0; index < count; index++) {
        if (!ui::IsRowVisible(view, index))
            continue;
        const Peer &peer = lan.peers[static_cast<size_t>(index)];
        ui::Rect row = ui::ListRow(view, index);
        float textY = row.y + (ROW_HEIGHT - ui::GetTextHeight()) / 2;
        std::string ping = peer.pingMs < 0 ? "ping ..." : "ping " + std::to_string(peer.pingMs) + " ms";
        ui::DrawTextAsWritten(row.x + 8, textY, peer.name, theme.text);
        ui::DrawTextAsWritten(row.x + ADDRESS_COLUMN, textY, network::FormatAddress(peer.address), theme.text);
        ui::DrawTextAsWritten(row.x + row.w - 8 - ui::MeasureText(ping), textY, ping, theme.dimText);
    }
    ui::EndList(view);

    ui::Panel messages = ui::DrawPanel(ui::Rect{MARGIN, MESSAGES_TOP, screen.w - 2 * MARGIN, MESSAGES_HEIGHT});
    ui::DrawPanelSection(messages, "Messages");
    for (size_t index = 0; index < lan.log.size(); index++) {
        std::string line = ui::ShortenToWidth(lan.log[index], messages.width - 8);
        ui::DrawTextAsWritten(messages.x + 8, messages.y + LOG_LINE_HEIGHT * static_cast<float>(index), line, theme.text);
    }
    // Each button sends its own message to everyone.
    ui::DrawHints(MARGIN, screen.h - HINTS_FROM_BOTTOM,
                  {{ui::GamepadGlyph(Button::A), MESSAGES[SDL_GAMEPAD_BUTTON_SOUTH]},
                   {ui::GamepadGlyph(Button::B), MESSAGES[SDL_GAMEPAD_BUTTON_EAST]},
                   {ui::GamepadGlyph(Button::X), MESSAGES[SDL_GAMEPAD_BUTTON_WEST]},
                   {ui::GamepadGlyph(Button::Y), MESSAGES[SDL_GAMEPAD_BUTTON_NORTH]},
                   {ui::GamepadGlyph(Button::BACK), "END"}});
    ui::EndFrame();
    SDL_RenderPresent(renderer);
}

// Shows what failed and its reason in a message box (answered with A), or on the debug screen without SDL's video.
int Fail(const char *what)
{
    std::string message = what;
    if (*SDL_GetError() != '\0')
        message += std::string(": ") + SDL_GetError();
    SDL_Log("lan: %s", message.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "LAN", message.c_str(), nullptr) &&
        graphics::video::SetMode(WIDTH, HEIGHT, 32, graphics::video::DEFAULT_REFRESH_HZ)) {
        debug::screen::Print("%s\n", message.c_str());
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
    if (!SDL_CreateWindowAndRenderer("LAN", WIDTH, HEIGHT, 0, &window, &renderer))
        return Fail("Window or renderer");
    SDL_SetRenderVSync(renderer, 1);
    // The widgets over SDL's frame: the renderer keeps the screen, its present shows them.
    if (!ui::OpenOverlay())
        SDL_Log("lan: the widgets did not open");
    ui::ListState peerList;

    Lan lan;
    lan.status = "Starting the network (DHCP waits up to 10 seconds)...";
    Draw(renderer, lan, false, peerList);
    bool joined = Join(lan);
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT)
                running = false;
            else if (event.type == SDL_EVENT_GAMEPAD_ADDED)
                SDL_OpenGamepad(event.gdevice.which);
            if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN)
                continue;
            Uint8 button = event.gbutton.button;
            if (joined && button <= SDL_GAMEPAD_BUTTON_NORTH) {
                Send(lan, EVERYONE, Encode("SAY", lan.ownId, lan.ownName, MESSAGES[button]));
                AddLog(lan, "You: " + std::string(MESSAGES[button]));
            } else if (button == SDL_GAMEPAD_BUTTON_BACK) {
                running = false;
            }
        }
        if (joined) {
            Receive(lan);
            Tick(lan);
        }
        Draw(renderer, lan, joined, peerList);
    }
    ui::Close();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
