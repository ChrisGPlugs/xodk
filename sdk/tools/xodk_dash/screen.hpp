// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The dash's screen, in the look of OXOS's trainers menu (the OXOS logo over "DEBUG DASHBOARD", a green CRT style with a
// sliding grid and sparks, rounded panels, status lamps and the button legend at the bottom), drawn on the GPU with the
// dash's canvas (canvas.hpp) in SDL's debug font, on a canvas 480 units tall: 640 wide at 480p, 854 at 720p (when the
// console offers it).
//
// Under the logo, the console's name and address; under them four tabs, each with the rest of the screen to itself:
// TITLES (the development builds), ADDRESS INFO (the console's network settings, edited with the pad, and the debugger's
// address), EXTENSIONS (OXOS's kernel extensions and their states), ACTIVITY LOG and EXIT (dashboard, reboot, power
// off); the console card with its lamps beside them all.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <xodk/network/network.hpp>
#include "address_settings.hpp"
#include "titles.hpp"

namespace dash::screen {

enum class Tab : uint8_t {
    TITLES,
    ADDRESS,
    EXTENSIONS,
    LOG,
    EXIT,
};
inline constexpr int TAB_COUNT = 5;

// The EXIT tab's buttons.
enum class ExitAction : uint8_t {
    DASHBOARD,
    REBOOT,
    POWER_OFF,
};
inline constexpr int EXIT_ACTION_COUNT = 3;

// The ADDRESS INFO tab's rows: the mode, the five addresses (address_settings::Address, one row each), SAVE AND APPLY.
inline constexpr int MODE_ROW = 0;
inline constexpr int FIRST_ADDRESS_ROW = 1;
inline constexpr int SAVE_ROW = FIRST_ADDRESS_ROW + address_settings::ADDRESS_COUNT;
inline constexpr int ADDRESS_ROW_COUNT = SAVE_ROW + 1;

// What the ADDRESS INFO tab shows and edits.
struct AddressEditor {
    address_settings::Editable values{};  // as edited, saved by SAVE AND APPLY
    bool changed = false;                 // values differ from what was saved
    int row = MODE_ROW;
    bool editing = false;                 // an address row is open: left and right pick an octet, up and down change it
    int octet = 0;
    xodk::network::Ipv4Address before{};  // the address being edited as it was, for B
    std::string status;                   // the last save's outcome
    bool statusIsProblem = false;
};

// One direction's transfers as the screen shows them.
struct TransferView {
    int running;            // 0: nothing moves this way
    double bytesPerSecond;  // averaged over the last seconds
    int64_t done;           // of the transfers whose size is known
    int64_t total;
    std::string name;       // the newest transfer's file
};

// What the main thread decides the screen shows; the rest (the log, the network, the clients, the console) is read
// from where it is kept.
struct View {
    Tab tab = Tab::TITLES;
    std::vector<titles::InstalledTitle> devBuilds;
    int selected = 0;      // the selected development build
    AddressEditor address;
    size_t logScroll = 0;  // log lines scrolled back from the newest
    int extensionSelected = 0;  // the selected row of the EXTENSIONS tab
    int exitSelected = 0;       // the selected ExitAction
    bool confirmingDelete = false;  // the TITLES tab asks whether to delete the selected build
    std::string question;           // a question answered with A (yes) or B (no) over the tab, empty when none
    std::string deleteRefusal;      // why it cannot be deleted (the dash runs from it), empty when it can
    bool launching = false;
    std::string message;   // what is starting, while launching
    TransferView upload{};
    TransferView download{};
};

// Sets the video mode (720p when offered, else 640 x 480), starts the GPU and makes the logo. False when the screen
// cannot be shown (the debug output says why).
[[nodiscard]] bool Open();

// Destroys what Open made and stops the GPU, before a launch.
void Close();

[[nodiscard]] bool IsOpen();

// How many lines the ACTIVITY LOG tab shows, for scrolling by a page.
[[nodiscard]] size_t GetLogLinesShown();

// Draws view (animated: call it every frame) and shows it at the next vertical blank.
void Draw(const View &view);

}  // namespace dash::screen
