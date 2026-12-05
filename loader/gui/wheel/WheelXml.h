// AddWheelButton's rules, its items as game GUI XML and the wheel's layout (see Wheel.cpp). No game names or hooks:
// wheeltest checks all of it, symtest's dry run uses Check.
//
// Coordinates are #waypoint_menu's: (0,0) at the portrait's center, +y up (the GUI's, as in the generated screen).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dk2ml.h"

namespace wheelxml {

constexpr size_t kMaxText = 512; // bytes copied per text
constexpr size_t kMaxKey = 63;
constexpr int kMaxButtons = 64; // more are refused: bounds the generated XML and the GUI callbacks

// The 4 slots around the portrait, on the arc of the game's own 64x64 toggles (go silent, always wait, speed sync at
// y -90): radius 111, 36 degrees past the outer toggles. The 4th (bottom right) holds "..." once more than 3 show.
constexpr int kMainSlots = 3;
constexpr float kSlotX = 105.0f;
constexpr float kSlotY = 35.0f;
constexpr int kIcon = 64; // drawn size; the game's wheel toggles are 64x64

// The "..." panel: a grid kPanelCols wide on a dark backing, dropping from the "..." button away from the portrait.
constexpr int kPanelCols = 3;
constexpr float kPitch = 68.0f; // cell to cell
constexpr float kPanelMargin = 6.0f; // backing past the outer cells
constexpr float kScreenMargin = 8.0f; // PanelFlips keeps the backing this far inside the screen

constexpr char kMenu[] = "#waypoint_menu";
constexpr char kMore[] = "#dk2ml_wb_more";
constexpr char kMoreClosed[] = "#dk2ml_wb_more_closed";
constexpr char kMoreOpen[] = "#dk2ml_wb_more_open";
constexpr char kMoreTexture[] = "data/textures/gui_ingame/waypoints/more_buttons.dds"; // the game's own "..."

// Items of older plugin builds that placed their own toggles on these slots (logged once if seen).
constexpr const char* kLegacyItems[] = {"#dk2ml_vlasers_unit", "#dk2ml_vlasers_light", "#dk2ml_vlasers_behave",
                                        "#dk2ml_lowready_unit"};

// The loader's copy of one look.
struct State {
    std::string icon, iconHover, label, tooltip;
    bool clickable;
};

// The loader's copy of a button's texts. id: its number, unique for the session (also in the names).
struct Button {
    int id;
    std::vector<State> states;
};

// nullptr if fine, else why refused (not the key's uniqueness). structSize >= sizeof(DK2ML_WheelButton); extra bytes
// ignored. copy: the loader's view of the struct (its pointers still the plugin's); states: copied.
const char* Check(const DK2ML_WheelButton* button, DK2ML_WheelButton* copy, std::vector<State>* states);
std::string CopyText(const char* s); // up to kMaxText bytes; "" for NULL

std::string ContainerName(int id); // #dk2ml_wb<id>: one button, moved into #waypoint_menu
std::string StateName(int id, int state); // #dk2ml_wb<id>_s<state>: one look; a clickable one's OnClick calls back
std::string BackingName(int rows, int cols); // #dk2ml_wb_panel<rows>_<cols>: the panel's backing for that grid

int PanelRows(int count); // rows for count panel buttons
int PanelCols(int count); // columns of the widest row

// Every button, hidden, at the top level (without the <GUIItems> wrapper); "..." and the backings only if they can
// be needed (more than kMainSlots buttons).
std::string Items(const std::vector<Button>& buttons);

// Slot order: the picked buttons that are visible, in pick order, then the other visible ones in their order.
// visible: button ids in registration order; picks: ids or -1.
std::vector<int> Order(const std::vector<int>& visible, const int (&picks)[kMainSlots]);

void MainOrigin(int slot, float* x, float* y); // slot 0..2: top left, top right, bottom left
void MoreOrigin(float* x, float* y); // bottom right

// Panel cell i of count; flipX/flipY mirror the panel around "..." (it grows left / up instead).
void PanelOrigin(int i, bool flipX, bool flipY, float* x, float* y);
// The backing's center for count panel buttons.
void BackingOrigin(int count, bool flipX, bool flipY, float* x, float* y);
float BackingWidth(int count);
float BackingHeight(int count);

// Whether the panel must flip to stay on screen. menuX/Y: #waypoint_menu's origin (from the GUI's center); halfW/H:
// half the GUI's size. Unflipped if it fits; flipped only where that fits better.
void PanelFlips(float menuX, float menuY, float halfW, float halfH, int count, bool* flipX, bool* flipY);

} // namespace wheelxml
