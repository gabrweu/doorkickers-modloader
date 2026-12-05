// The trooper wheel's generated XML and layout (loader/gui/wheel/WheelXml.cpp) without the game: well-formed next to
// the Modloader screen and the Esc-menu buttons, names unique, every clickable look calling back through its own
// button; AddWheelButton's rules; the slot order with the player's picks; the 3 slots, "..." and its panel.
#include <cmath>
#include <cstdio>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "../loader/gui/menubuttons/MenuButtonsXml.h"
#include "../loader/gui/nativemods/NativeModsScreenXml.h"
#include "../loader/gui/wheel/WheelXml.h"

namespace sx = screenxml;
namespace wx = wheelxml;

namespace {

int g_failures = 0;

void Expect(const char* test, bool ok)
{
    printf("%-72s %s\n", test, ok ? "ok" : "FAILED");
    if (!ok) {
        ++g_failures;
    }
}

// the entity starting at xml[at], up to its ';', is one of XML's five
bool KnownEntity(const std::string& xml, size_t at)
{
    size_t semi = xml.find(';', at);
    std::string ent = semi == std::string::npos ? "" : xml.substr(at, semi - at + 1);
    return ent == "&amp;" || ent == "&lt;" || ent == "&gt;" || ent == "&quot;" || ent == "&apos;";
}

// Minimal XML well-formedness: matching tags, quoted attributes, no raw '<' or '&' outside entities.
bool WellFormed(const std::string& xml, std::string* error)
{
    std::vector<std::string> stack;
    size_t i = 0;
    while (i < xml.size()) {
        if (xml[i] == '&') {
            if (!KnownEntity(xml, i)) {
                *error = "bad entity at " + std::to_string(i);
                return false;
            }
            i = xml.find(';', i) + 1;
            continue;
        }
        if (xml[i] != '<') {
            ++i;
            continue;
        }

        // find the tag's end, skipping '>' inside quoted attribute values
        size_t end = i + 1;
        char quote = 0;
        for (; end < xml.size(); ++end) {
            char c = xml[end];
            if (quote) {
                if (c == quote) {
                    quote = 0;
                } else if (c == '<') {
                    *error = "raw '<' inside an attribute at " + std::to_string(end);
                    return false;
                } else if (c == '&' && !KnownEntity(xml, end)) {
                    *error = "raw '&' inside an attribute at " + std::to_string(end);
                    return false;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                break;
            }
        }
        if (end >= xml.size()) {
            *error = "unterminated tag at " + std::to_string(i);
            return false;
        }

        std::string tag = xml.substr(i + 1, end - i - 1);
        if (tag.empty()) {
            *error = "empty tag";
            return false;
        }

        bool closing = tag[0] == '/';
        bool selfClosing = tag.back() == '/';
        std::string name = tag.substr(closing ? 1 : 0);
        name = name.substr(0, name.find_first_of(" /\t\r\n"));
        if (closing) {
            if (stack.empty() || stack.back() != name) {
                *error = "</" + name + "> doesn't match <" + (stack.empty() ? "" : stack.back()) + ">";
                return false;
            }
            stack.pop_back();
        } else if (!selfClosing) {
            stack.push_back(name);
        }
        i = end + 1;
    }

    if (!stack.empty()) {
        *error = "unclosed <" + stack.back() + ">";
        return false;
    }
    return true;
}

std::map<std::string, int> Names(const std::string& doc)
{
    std::map<std::string, int> names;
    std::regex nameAttr("name=\"([^\"]*)\"");
    for (auto it = std::sregex_iterator(doc.begin(), doc.end(), nameAttr); it != std::sregex_iterator(); ++it) {
        ++names[(*it)[1].str()];
    }
    return names;
}

wx::State Look(const char* icon, const char* label, const char* tooltip, bool clickable)
{
    return {icon, "", label, tooltip, clickable};
}

std::vector<wx::Button> MakeButtons(int count)
{
    std::vector<wx::Button> buttons;
    for (int i = 0; i < count; ++i) {
        wx::Button b;
        b.id = i * 2; // ids needn't be dense: a switched-off plugin's buttons are left out
        b.states = {Look("data/textures/hud/x_off.dds", "", "Off: <click> & \"go\"", true),
                    {"data/textures/hud/x_on.dds", "data/textures/hud/x_on_hover.dds", "", "@menu_on", true},
                    Look("", "N/A", "none", false)};
        buttons.push_back(b);
    }
    return buttons;
}

void TestXml()
{
    std::vector<sx::Page> pages(1);
    pages[0].title = "Modloader";
    pages[0].options = {{DK2ML_OPTION_HEADER, "Trooper wheel", ""},
                        {DK2ML_OPTION_CHOICE, "Main slot 1", "", 0, 1, {"Automatic (load order)", "Low ready"}}};
    sx::Result screen = sx::Build(pages);
    std::vector<menuxml::Button> esc = {{0, "", "", "", "CAM"}};

    std::vector<wx::Button> buttons = MakeButtons(7);
    std::string items = wx::Items(buttons);
    std::string doc = "<GUIItems>" + sx::MainMenuButton(false) + screen.xml + menuxml::Items(esc) + items +
                      "</GUIItems>"; // as NativeModsButton.cpp merges them

    std::string error;
    bool wellFormed = WellFormed(doc, &error);
    if (!wellFormed) {
        printf("  %s\n", error.c_str());
    }
    Expect("wheel: XML is well-formed with the screen and the Esc-menu buttons", wellFormed);

    std::map<std::string, int> names = Names(doc);
    bool unique = true;
    for (auto& [name, count] : names) {
        unique &= count == 1;
    }
    Expect("wheel: names unique next to the screen's and the Esc-menu buttons'", unique);

    bool all = true;
    for (const wx::Button& b : buttons) {
        all &= names.count(wx::ContainerName(b.id)) == 1;
        for (size_t k = 0; k < b.states.size(); ++k) {
            all &= names.count(wx::StateName(b.id, static_cast<int>(k))) == 1;
        }
    }
    Expect("wheel: a container and a button per look", all);

    // each look's Button up to its end; clickable ones call back through their own container, the others don't click
    std::regex look("<Button name=\"(#dk2ml_wb(\\d+))_s(\\d+)\"([\\s\\S]*?)</Button>");
    int clickable = 0, inert = 0;
    bool ownTarget = true, inertOk = true, hidden = true;
    for (auto it = std::sregex_iterator(items.begin(), items.end(), look); it != std::sregex_iterator(); ++it) {
        std::string body = (*it)[4].str();
        hidden &= body.find("hidden=\"true\"") != std::string::npos;
        if ((*it)[3].str() == "2") {
            ++inert;
            inertOk &= body.find("OnClick") == std::string::npos && body.find("OnHover") == std::string::npos;
        } else {
            ++clickable;
            ownTarget &= body.find("type=\"Callback\" target=\"" + (*it)[1].str() + "\"") != std::string::npos;
        }
    }
    Expect("wheel: each clickable look calls back through its own container", clickable == 14 && ownTarget);
    Expect("wheel: a look that isn't clickable has no hover or click", inert == 7 && inertOk);
    Expect("wheel: every look starts hidden", hidden);
    Expect("wheel: buttons start hidden",
           items.find("name=\"" + wx::ContainerName(0) + "\" origin=\"0 0\" hidden=\"true\"") != std::string::npos);
    Expect("wheel: text escaped, no game text keys",
           items.find("Off: &lt;click&gt; &amp; &quot;go&quot;") != std::string::npos &&
               items.find("\"@") == std::string::npos);
    Expect("wheel: the hover icon, else the icon; a label without an icon",
           items.find("x_on_hover.dds") != std::string::npos && items.find("text=\"N/A\"") != std::string::npos);

    // "..." and the backings: 7 buttons leave up to 4 in the panel: 1, 2, 3 wide in one row, then 2 rows of 3
    bool more = names.count(wx::kMore) == 1 && names.count(wx::kMoreClosed) == 1 && names.count(wx::kMoreOpen) == 1;
    Expect("wheel: a \"...\" button with a closed and an open look, the game's texture",
           more && items.find(wx::kMoreTexture) != std::string::npos);
    Expect("wheel: \"...\" calls back through its own container",
           items.find(std::string("type=\"Callback\" target=\"") + wx::kMore + "\"") != std::string::npos);
    bool backings = names.count(wx::BackingName(1, 1)) && names.count(wx::BackingName(1, 2)) &&
                    names.count(wx::BackingName(1, 3)) && names.count(wx::BackingName(2, 3)) &&
                    !names.count(wx::BackingName(3, 3));
    Expect("wheel: a backing per panel shape the buttons can make", backings);
    Expect("wheel: backings catch the clicks under the panel", items.find("stealFocus=\"true\"") != std::string::npos);

    std::string three = wx::Items(MakeButtons(3));
    Expect("wheel: 3 buttons or fewer: no \"...\" and no backings",
           three.find(wx::kMore) == std::string::npos && three.find("#dk2ml_wb_panel") == std::string::npos);
    Expect("wheel: no buttons, no XML", wx::Items({}).empty());
}

int Noop(uint32_t, void*)
{
    return 0;
}

void Click(uint32_t, void*) {}

void TestCheck()
{
    DK2ML_WheelState states[] = {{"data/a.dds", nullptr, nullptr, "tip", 1}, {nullptr, nullptr, "LR", nullptr, 0}};
    DK2ML_WheelButton good = {sizeof(DK2ML_WheelButton)};
    good.key = "era.test";
    good.name = "Test";
    good.states = states;
    good.stateCount = 2;
    good.getState = Noop;
    good.onClick = Click;

    DK2ML_WheelButton copy;
    std::vector<wx::State> copied;
    Expect("Check: a valid button", !wx::Check(&good, &copy, &copied) && copied.size() == 2 &&
                                        copied[0].icon == "data/a.dds" && copied[0].clickable &&
                                        copied[1].label == "LR" && !copied[1].clickable && copy.getState == Noop);

    struct Bigger {
        DK2ML_WheelButton b;
        int extra;
    } bigger = {good, 7};

    bigger.b.structSize = sizeof(Bigger);
    Expect("Check: a bigger struct (a newer plugin) is accepted", !wx::Check(&bigger.b, &copy, &copied));

    auto refused = [&](DK2ML_WheelButton b) { return wx::Check(&b, &copy, &copied) != nullptr; };
    DK2ML_WheelButton b = good;
    b.structSize = sizeof(DK2ML_WheelButton) - sizeof(void*);
    Expect("Check: refuses a short structSize", refused(b));
    Expect("Check: refuses NULL", wx::Check(nullptr, &copy, &copied) != nullptr);

    const char* badKeys[] = {nullptr, "", "has space", "tab\tkey",
                             "0123456789012345678901234567890123456789012345678901234567890123"}; // 64
    bool keys = true;
    for (const char* key : badKeys) {
        b = good;
        b.key = key;
        keys &= refused(b);
    }
    b = good;
    b.key = "012345678901234567890123456789012345678901234567890123456789012"; // 63
    Expect("Check: refuses a missing, spaced or too long key; 63 characters is fine", keys && !refused(b));

    b = good;
    b.name = "";
    Expect("Check: refuses no name", refused(b));
    b = good;
    b.stateCount = 0;
    bool counts = refused(b);
    b.stateCount = DK2ML_WHEEL_MAX_STATES + 1;
    counts &= refused(b);
    b = good;
    b.states = nullptr;
    Expect("Check: refuses 0 states, too many, or none given", counts && refused(b));

    DK2ML_WheelState blank[] = {{"data/a.dds", nullptr, nullptr, nullptr, 1}, {nullptr, nullptr, "", nullptr, 1}};
    b = good;
    b.states = blank;
    Expect("Check: refuses a look with neither an icon nor a label", refused(b) && copied.empty());

    b = good;
    b.getState = nullptr;
    bool callbacks = refused(b);
    b = good;
    b.onClick = nullptr;
    Expect("Check: refuses a NULL getState or onClick", callbacks && refused(b));
}

void TestOrder()
{
    int none[wx::kMainSlots] = {-1, -1, -1};
    Expect("Order: no picks: load order", wx::Order({0, 1, 2, 3, 4}, none) == std::vector<int>({0, 1, 2, 3, 4}));

    int picks[wx::kMainSlots] = {4, -1, 2};
    Expect("Order: the picks first, in slot order, then the rest",
           wx::Order({0, 1, 2, 3, 4}, picks) == std::vector<int>({4, 2, 0, 1, 3}));

    Expect("Order: a picked button hidden for this trooper leaves no gap",
           wx::Order({0, 1, 2, 3}, picks) == std::vector<int>({2, 0, 1, 3}));

    int twice[wx::kMainSlots] = {3, 3, 1};
    Expect("Order: a button picked twice shows once", wx::Order({0, 1, 2, 3}, twice) == std::vector<int>({3, 1, 0, 2}));

    int unknown[wx::kMainSlots] = {9, -1, 40};
    Expect("Order: picks of buttons not visible change nothing",
           wx::Order({0, 1}, unknown) == std::vector<int>({0, 1}));
    Expect("Order: nothing visible", wx::Order({}, picks).empty());
}

bool Near(float a, float b)
{
    return std::fabs(a - b) < 0.01f;
}

void TestLayout()
{
    float x[3], y[3], mx, my;
    for (int s = 0; s < 3; ++s) {
        wx::MainOrigin(s, &x[s], &y[s]);
    }
    wx::MoreOrigin(&mx, &my);
    Expect("layout: slots top left, top right, bottom left; \"...\" bottom right",
           x[0] < 0 && y[0] > 0 && x[1] > 0 && y[1] > 0 && x[2] < 0 && y[2] < 0 && mx > 0 && my < 0);
    bool arc = true;
    for (int s = 0; s < 3; ++s) {
        arc &= Near(std::hypot(x[s], y[s]), std::hypot(mx, my));
    }
    Expect("layout: all 4 on one arc around the portrait (radius 111)",
           arc && std::hypot(mx, my) > 108 && std::hypot(mx, my) < 114);

    Expect("layout: panel rows and columns",
           wx::PanelRows(0) == 0 && wx::PanelRows(1) == 1 && wx::PanelRows(3) == 1 && wx::PanelRows(4) == 2 &&
               wx::PanelRows(9) == 3 && wx::PanelCols(1) == 1 && wx::PanelCols(2) == 2 && wx::PanelCols(7) == 3);

    // the panel drops from "...": first cell straight under it, then right, then the next row down
    float px[5], py[5];
    for (int i = 0; i < 5; ++i) {
        wx::PanelOrigin(i, false, false, &px[i], &py[i]);
    }
    Expect("layout: panel cell 0 right under \"...\"", Near(px[0], mx) && Near(py[0], my - wx::kPitch));
    Expect("layout: panel rows of 3 going right, then down",
           Near(px[1], mx + wx::kPitch) && Near(px[2], mx + 2 * wx::kPitch) && Near(py[2], py[0]) && Near(px[3], mx) &&
               Near(py[3], my - 2 * wx::kPitch) && Near(px[4], px[1]));

    float fx, fy;
    wx::PanelOrigin(4, true, true, &fx, &fy);
    Expect("layout: a flipped panel mirrors around \"...\"", Near(fx, 2 * mx - px[4]) && Near(fy, 2 * my - py[4]));

    // the backing covers every cell with its margin, for each panel size
    bool covers = true;
    for (int count = 1; count <= 12; ++count) {
        for (int flip = 0; flip < 4; ++flip) {
            bool fX = flip & 1, fY = (flip & 2) != 0;
            float bx, by;
            wx::BackingOrigin(count, fX, fY, &bx, &by);
            float hw = wx::BackingWidth(count) / 2, hh = wx::BackingHeight(count) / 2;
            for (int i = 0; i < count; ++i) {
                float cx, cy;
                wx::PanelOrigin(i, fX, fY, &cx, &cy);
                float edge = wx::kIcon / 2.0f + wx::kPanelMargin;
                covers &= cx - edge >= bx - hw - 0.01f && cx + edge <= bx + hw + 0.01f &&
                          cy - edge >= by - hh - 0.01f && cy + edge <= by + hh + 0.01f;
            }
        }
    }
    Expect("layout: the backing covers every panel cell (1-12 buttons, all flips)", covers);
    Expect("layout: backing sizes", Near(wx::BackingWidth(1), 76) && Near(wx::BackingWidth(5), 76 + 2 * 68) &&
                                        Near(wx::BackingHeight(3), 76) && Near(wx::BackingHeight(4), 76 + 68));
}

void TestFlips()
{
    // a 2560x1440 GUI: half 1280x720
    bool fx, fy;
    wx::PanelFlips(0, 0, 1280, 720, 4, &fx, &fy);
    Expect("flips: a wheel in the middle doesn't flip", !fx && !fy);
    wx::PanelFlips(1200, 0, 1280, 720, 4, &fx, &fy);
    Expect("flips: near the right edge it grows left", fx && !fy);
    wx::PanelFlips(0, -650, 1280, 720, 9, &fx, &fy);
    Expect("flips: near the bottom it grows up", !fx && fy);
    wx::PanelFlips(1200, -650, 1280, 720, 9, &fx, &fy);
    Expect("flips: in the bottom right corner both", fx && fy);
    wx::PanelFlips(-1200, 650, 1280, 720, 9, &fx, &fy);
    Expect("flips: in the top left corner neither (it grows right and down)", !fx && !fy);
    wx::PanelFlips(0, 0, 0, 0, 4, &fx, &fy);
    Expect("flips: unknown screen size: no flip", !fx && !fy);
}

} // namespace

int main()
{
    TestXml();
    TestCheck();
    TestOrder();
    TestLayout();
    TestFlips();

    printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
