#include "WheelXml.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

#include "gui/GuiXml.h"

// The look of the game's own wheel toggles (waypoints.xml): a bare 64x64 icon, its hover texture on hover, shrunk to
// 0.9 while pressed. A label look draws its own body in the Modloader screen's palette, like a label Esc-menu button.

namespace wheelxml {

namespace {

// The minimum structSize; bytes past sizeof(DK2ML_WheelButton) are ignored.
constexpr uint32_t kMinSize = offsetof(DK2ML_WheelButton, user) + sizeof(void*);

using guixml::HasText;
using guixml::Square;

constexpr const char* kPressed = " scaleX=\"0.9\" scaleY=\"0.9\"";

std::string Icon(const std::string& texture, const char* extra = "")
{
    return guixml::Icon(texture, kIcon, "", extra);
}

std::string Label(const std::string& text, const char* color)
{
    return guixml::Label(text, kIcon - 8, color);
}

std::string Tooltip(const std::string& text)
{
    return text.empty() ? "" : " tooltip=\"" + screenxml::Escape(text) + "\"";
}

const char* KeyError(const char* key)
{
    if (!HasText(key)) {
        return "no key";
    }
    size_t length = strnlen(key, kMaxKey + 1);
    if (length > kMaxKey) {
        return "key longer than 63 characters";
    }
    for (size_t i = 0; i < length; ++i) {
        if (key[i] <= ' ' || key[i] > '~') {
            return "key has characters other than printable ASCII (no spaces)";
        }
    }
    return nullptr;
}

std::string OneState(int id, int k, const State& s)
{
    std::string normal, hover, click;
    if (!s.icon.empty()) {
        const std::string& hoverIcon = s.iconHover.empty() ? s.icon : s.iconHover;
        normal = Icon(s.icon);
        hover = Icon(hoverIcon);
        click = Icon(hoverIcon, kPressed);
    } else {
        normal = Square(kIcon, "40392b") + Label(s.label, "f0e3cc");
        hover = Square(kIcon, "f97b03") + Label(s.label, "201f1b");
        click = Square(kIcon, "f97b03", kPressed) + Label(s.label, "201f1b");
    }

    std::ostringstream x;
    // every look starts hidden: Wheel.cpp shows the one getState picks
    x << "<Button name=\"" << StateName(id, k) << "\" origin=\"0 0\" sizeX=\"" << kIcon << "\" sizeY=\"" << kIcon
      << "\" hidden=\"true\"" << Tooltip(s.tooltip) << ">" << normal;
    if (s.clickable) {
        x << "<OnHover>" << hover << "</OnHover>"
          << "<OnClick>" << click << "<Action type=\"Callback\" target=\"" << ContainerName(id) << "\"/></OnClick>";
    }
    x << "</Button>";
    return x.str();
}

std::string OneButton(const Button& b)
{
    std::string xml = "<Item name=\"" + ContainerName(b.id) + "\" origin=\"0 0\" hidden=\"true\">";
    for (size_t k = 0; k < b.states.size(); ++k) {
        xml += OneState(b.id, static_cast<int>(k), b.states[k]);
    }
    return xml + "</Item>";
}

// The game's "..." texture; open: tinted gold like its toggles' hover rim
std::string MoreButton(const char* name, bool open)
{
    std::string tex = std::string("<RenderObject2D texture=\"") + kMoreTexture + "\" sizeX=\"" + std::to_string(kIcon) +
                      "\" sizeY=\"" + std::to_string(kIcon) + "\"";
    const char* normalColor = open ? " color=\"f8c000\"" : "";
    const char* tooltip = open ? "Close the other mod buttons" : "More mod buttons";

    std::ostringstream x;
    x << "<Button name=\"" << name << "\" origin=\"0 0\" sizeX=\"" << kIcon << "\" sizeY=\"" << kIcon << "\""
      << (open ? " hidden=\"true\"" : "") << " tooltip=\"" << tooltip << "\">" << tex << normalColor << "/>"
      << "<OnHover>" << tex << " color=\"" << (open ? "ffd870" : "ffe8b0") << "\"/></OnHover>"
      << "<OnClick>" << tex << " color=\"f8c000\"" << kPressed << "/>"
      << "<Action type=\"Callback\" target=\"" << kMore << "\"/></OnClick>"
      << "</Button>";
    return x.str();
}

// A click catcher with a dark body, so the panel hides the ring under it and clicks between cells reach nothing.
std::string Backing(int rows, int cols)
{
    int count = rows == 1 ? cols : kPanelCols * rows;
    int w = static_cast<int>(BackingWidth(count));
    int h = static_cast<int>(BackingHeight(count));
    std::ostringstream x;
    x << "<Item name=\"" << BackingName(rows, cols) << "\" origin=\"0 0\" sizeX=\"" << w << "\" sizeY=\"" << h
      << "\" stealFocus=\"true\" hidden=\"true\">"
      << "<StaticImage origin=\"0 0\"><RenderObject2D texture=\"" << guixml::kTex << "square.tga\" sizeX=\"" << w
      << "\" sizeY=\"" << h << "\" color=\"0c0b0be0\"/></StaticImage>"
      << "</Item>";
    return x.str();
}

float DirX(bool flipX)
{
    return flipX ? -1.0f : 1.0f;
}

float DirY(bool flipY)
{
    return flipY ? 1.0f : -1.0f; // down unless flipped
}

} // namespace

std::string CopyText(const char* s)
{
    return s ? std::string(s, strnlen(s, kMaxText)) : std::string();
}

const char* Check(const DK2ML_WheelButton* button, DK2ML_WheelButton* copy, std::vector<State>* states)
{
    *copy = {};
    states->clear();
    if (!button || button->structSize < kMinSize) {
        return "unknown button layout (set structSize = sizeof(DK2ML_WheelButton))";
    }

    memcpy(copy, button, std::min<size_t>(button->structSize, sizeof(*copy)));
    if (const char* error = KeyError(copy->key)) {
        return error;
    }
    if (!HasText(copy->name)) {
        return "no name (the Modloader screen shows it)";
    }
    if (!copy->states || copy->stateCount == 0) {
        return "no states";
    }
    if (copy->stateCount > DK2ML_WHEEL_MAX_STATES) {
        return "more than DK2ML_WHEEL_MAX_STATES states";
    }
    if (!copy->getState || !copy->onClick) {
        return "no getState or onClick";
    }

    for (uint32_t k = 0; k < copy->stateCount; ++k) {
        const DK2ML_WheelState& s = copy->states[k];
        if (!HasText(s.icon) && !HasText(s.label)) {
            states->clear();
            return "a state with neither an icon nor a label";
        }
        states->push_back(
            {CopyText(s.icon), CopyText(s.iconHover), CopyText(s.label), CopyText(s.tooltip), s.clickable != 0});
    }
    return nullptr;
}

std::string ContainerName(int id)
{
    return "#dk2ml_wb" + std::to_string(id);
}

std::string StateName(int id, int state)
{
    return ContainerName(id) + "_s" + std::to_string(state);
}

std::string BackingName(int rows, int cols)
{
    return "#dk2ml_wb_panel" + std::to_string(rows) + "_" + std::to_string(cols);
}

int PanelRows(int count)
{
    return count <= 0 ? 0 : (count + kPanelCols - 1) / kPanelCols;
}

int PanelCols(int count)
{
    return std::min(std::max(count, 0), kPanelCols);
}

std::string Items(const std::vector<Button>& buttons)
{
    std::string xml;
    for (const Button& b : buttons) {
        xml += OneButton(b);
    }

    int panelMax = static_cast<int>(buttons.size()) - kMainSlots;
    if (panelMax <= 0) {
        return xml;
    }
    xml += std::string("<Item name=\"") + kMore + "\" origin=\"0 0\" hidden=\"true\">" +
           MoreButton(kMoreClosed, false) + MoreButton(kMoreOpen, true) + "</Item>";
    for (int cols = 1; cols <= PanelCols(panelMax); ++cols) {
        xml += Backing(1, cols);
    }
    for (int rows = 2; rows <= PanelRows(panelMax); ++rows) {
        xml += Backing(rows, kPanelCols);
    }
    return xml;
}

std::vector<int> Order(const std::vector<int>& visible, const int (&picks)[kMainSlots])
{
    std::vector<int> order;
    auto isVisible = [&](int id) { return std::find(visible.begin(), visible.end(), id) != visible.end(); };
    auto placed = [&](int id) { return std::find(order.begin(), order.end(), id) != order.end(); };
    for (int id : picks) {
        if (id >= 0 && isVisible(id) && !placed(id)) {
            order.push_back(id);
        }
    }
    for (int id : visible) {
        if (!placed(id)) {
            order.push_back(id);
        }
    }
    return order;
}

void MainOrigin(int slot, float* x, float* y)
{
    *x = slot == 1 ? kSlotX : -kSlotX;
    *y = slot == 2 ? -kSlotY : kSlotY;
}

void MoreOrigin(float* x, float* y)
{
    *x = kSlotX;
    *y = -kSlotY;
}

void PanelOrigin(int i, bool flipX, bool flipY, float* x, float* y)
{
    float mx, my;
    MoreOrigin(&mx, &my);
    int col = i % kPanelCols;
    int row = i / kPanelCols;
    *x = mx + DirX(flipX) * kPitch * static_cast<float>(col);
    *y = my + DirY(flipY) * kPitch * static_cast<float>(row + 1);
}

void BackingOrigin(int count, bool flipX, bool flipY, float* x, float* y)
{
    float mx, my;
    MoreOrigin(&mx, &my);
    int cols = PanelCols(count);
    int rows = PanelRows(count);
    *x = mx + DirX(flipX) * kPitch * static_cast<float>(cols - 1) / 2.0f;
    *y = my + DirY(flipY) * kPitch * static_cast<float>(rows + 1) / 2.0f;
}

float BackingWidth(int count)
{
    return kPitch * static_cast<float>(PanelCols(count) - 1) + kIcon + 2 * kPanelMargin;
}

float BackingHeight(int count)
{
    return kPitch * static_cast<float>(PanelRows(count) - 1) + kIcon + 2 * kPanelMargin;
}

void PanelFlips(float menuX, float menuY, float halfW, float halfH, int count, bool* flipX, bool* flipY)
{
    *flipX = false;
    *flipY = false;
    if (count <= 0 || halfW <= 0 || halfH <= 0) {
        return;
    }

    float w = BackingWidth(count) / 2.0f;
    float h = BackingHeight(count) / 2.0f;
    // how far each choice pokes out of the screen (0: fits)
    auto overX = [&](bool flip) {
        float cx, cy;
        BackingOrigin(count, flip, false, &cx, &cy);
        float left = menuX + cx - w, right = menuX + cx + w;
        float limit = halfW - kScreenMargin;
        return std::max(0.0f, right - limit) + std::max(0.0f, -limit - left);
    };
    auto overY = [&](bool flip) {
        float cx, cy;
        BackingOrigin(count, false, flip, &cx, &cy);
        float bottom = menuY + cy - h, top = menuY + cy + h;
        float limit = halfH - kScreenMargin;
        return std::max(0.0f, top - limit) + std::max(0.0f, -limit - bottom);
    };
    *flipX = overX(true) < overX(false);
    *flipY = overY(true) < overY(false);
}

} // namespace wheelxml
