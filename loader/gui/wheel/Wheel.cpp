// AddWheelButton: plugins' per-trooper buttons on the right-click wheel (#waypoint_menu); called from Plugins.cpp,
// GameHooks.cpp, NativeModsButton.cpp and the Modloader screen.
//
// Before AddWheelButton, each mod hooked GameGUI::OpenWaypointMenu, moved its own items into the wheel and put them on
// a slot agreed on by hand in comments; the 4 clean slots ran out. Now the loader makes the items (WheelXml.cpp), merges
// them with the Modloader button's document, moves them into the wheel once per GUI load and lays them out on every
// open and every frame while it's open: up to 3 in the slots, then "..." in the 4th, which opens a panel with the rest.
// The player picks the 3 on the Modloader screen (dk2ml.ini [wheel]); unpicked, load order fills them. getState runs
// under __try here; onClick through GuiThunks.cpp's callbacks, crash-contained there. The wheel pauses the game, so
// running getState every frame while it's open costs nothing that matters, and keeps it current (e.g. after a hotkey).
#include "Loader.h"

#include <malloc.h> // _resetstkoflw

#include <cmath>
#include <cstring>

#include "gui/GameUi.h"
#include "WheelXml.h"

using namespace gameui;

namespace {

namespace wx = wheelxml;

struct Entry {
    HMODULE owner;
    std::string key, name;
    std::vector<wx::State> states;
    int (*getState)(uint32_t trooperId, void* user);
    void (*onClick)(uint32_t trooperId, void* user);
    void* user;
    volatile bool faulted; // owner switched off: hidden, no more calls
    bool warnedState; // getState returned past its states (logged once)

    // per GUI load
    bool inDocument; // in this load's merged XML
    void* container;
    std::vector<void*> looks;
    bool failed; // couldn't attach: left hidden
    int look; // shown look, -1: none
    bool shown;
    float x, y; // last origin set
};

// Added only during init; the main thread reads them lock-free after. The lock is for Wheel_FaultOwner, which runs on
// the crashing plugin's thread.
std::vector<Entry> g_entries;
SRWLOCK g_lock = SRWLOCK_INIT;
bool g_open = false;
void (*g_onCrash)(HMODULE owner) = nullptr;

bool g_hooked = false;
bool g_menuReady = false; // the merged document (Modloader menu) is available

// per GUI load
struct Ui {
    void* menu = nullptr;
    bool wired = false;
    bool checkedLegacy = false; // LogLegacyOnce looked while the wheel was open
    bool gaveUp = false; // no #waypoint_menu: a UI mod replaced it
    void* more = nullptr;
    void* moreClosed = nullptr;
    void* moreOpen = nullptr;
    bool moreShown = false;
    int moreLook = -1; // 0 closed, 1 open
    float moreX = NAN, moreY = NAN;

    struct Backing {
        int rows, cols;
        void* item;
        bool shown;
        float x, y;
    };

    std::vector<Backing> backings;
    int builtCount = 0; // buttons in this load's document
};

Ui g_ui;
uint32_t g_trooper = 0; // whose wheel is open
bool g_panelOpen = false;
bool g_wasShown = false;
bool g_loggedGaveUp = false;
bool g_loggedAttach = false;
bool g_loggedLegacy = false;

// the player's picks: entry ids (-1: Automatic), and the keys as saved (kept even if no plugin has them now)
int g_picks[wx::kMainSlots] = {-1, -1, -1};
std::string g_pickKeys[wx::kMainSlots];

// the Modloader screen's slot pickers (loader-owned options; stable once built)
std::vector<OptionEntry> g_options;
int g_pickValues[wx::kMainSlots] = {}; // choice index: 0 Automatic, then entry id + 1

thread_local DWORD t_code;

int Filter(DWORD code)
{
    t_code = code;
    return EXCEPTION_EXECUTE_HANDLER;
}

// No destructors in here (__try). t_callbackOwner: the callback's plugin, then the outer one.
bool CallGetState(const Entry& e, uint32_t trooper, int* state)
{
    HMODULE outer = t_callbackOwner;
    t_callbackOwner = e.owner;
    bool ok = true;
    __try {
        *state = e.getState(trooper, e.user);
    } __except (Filter(GetExceptionCode())) {
        ok = false;
    }
    t_callbackOwner = outer;
    return ok;
}

void Contain(HMODULE owner)
{
    if (t_code == EXCEPTION_STACK_OVERFLOW) {
        _resetstkoflw();
    }
    LogF("%ls crashed in its wheel button's getState (exception 0x%08lX)", Log_ModuleName(owner).c_str(), t_code);
    Wheel_FaultOwner(owner);
    if (g_onCrash) {
        g_onCrash(owner); // its hooks, events and options too
    }
}

void Show(void* item, bool* shown, bool show)
{
    if (item && *shown != show) {
        Gui_Show(item, show ? 1 : 0);
        *shown = show;
    }
}

void Place(void* item, float* lastX, float* lastY, float x, float y)
{
    if (item && (*lastX != x || *lastY != y)) {
        Gui_SetOrigin(item, x, y);
        *lastX = x;
        *lastY = y;
    }
}

std::wstring Ini()
{
    return Plugins_Ini();
}

std::wstring Wide(const std::string& s)
{
    return std::wstring(s.begin(), s.end()); // keys are printable ASCII
}

std::string Narrow(const std::wstring& w)
{
    std::string s;
    for (wchar_t c : w) {
        s += c > 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
    return s;
}

int FindKey(const std::string& key)
{
    for (size_t i = 0; i < g_entries.size(); ++i) {
        if (g_entries[i].key == key) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::string ModTitle(HMODULE owner)
{
    for (const ModEntry& m : Plugins_Mods()) {
        for (HMODULE h : m.modules) {
            if (h == owner) {
                std::string title;
                int n = WideCharToMultiByte(CP_UTF8, 0, m.title.c_str(), -1, nullptr, 0, nullptr, nullptr);
                if (n > 1) {
                    title.resize(static_cast<size_t>(n - 1));
                    WideCharToMultiByte(CP_UTF8, 0, m.title.c_str(), -1, title.data(), n, nullptr, nullptr);
                }
                return title;
            }
        }
    }
    return "another mod";
}

// --- the slot picks (dk2ml.ini [wheel] slot1..3) ---

void ReadPicks()
{
    for (int s = 0; s < wx::kMainSlots; ++s) {
        wchar_t buffer[128] = {};
        std::wstring name = L"slot" + std::to_wstring(s + 1);
        GetPrivateProfileStringW(L"wheel", name.c_str(), L"", buffer, 128, Ini().c_str());
        g_pickKeys[s] = Narrow(buffer);
        g_picks[s] = g_pickKeys[s].empty() ? -1 : FindKey(g_pickKeys[s]);
        g_pickValues[s] = g_picks[s] + 1;
    }
}

void WritePick(int s)
{
    std::wstring name = L"slot" + std::to_wstring(s + 1);
    if (!WritePrivateProfileStringW(L"wheel", name.c_str(), Wide(g_pickKeys[s]).c_str(), Ini().c_str())) {
        LogF("wheel buttons: couldn't save the slot pick to dk2ml.ini (error %lu)", GetLastError());
    }
}

// onChange of a slot picker; user: the slot. A button picked for another slot leaves that one (Automatic there).
void OnPickChanged(const DK2ML_Option*, void* user)
{
    int s = static_cast<int>(reinterpret_cast<intptr_t>(user));
    int value = g_pickValues[s];
    int id = value - 1;
    if (id < -1 || id >= static_cast<int>(g_entries.size())) {
        id = -1;
        g_pickValues[s] = 0;
    }

    g_picks[s] = id;
    g_pickKeys[s] = id >= 0 ? g_entries[id].key : std::string();
    WritePick(s);
    for (int other = 0; other < wx::kMainSlots; ++other) {
        if (other != s && id >= 0 && g_picks[other] == id) {
            g_picks[other] = -1;
            g_pickValues[other] = 0;
            g_pickKeys[other].clear();
            WritePick(other);
        }
    }
    Screen_SyncLoaderOptions(); // the slot it left shows Automatic
}

void BuildOptions()
{
    g_options.clear();
    if (g_entries.empty()) {
        return;
    }

    std::vector<std::string> choices = {"Automatic (load order)"};
    for (const Entry& e : g_entries) {
        int sameName = 0;
        for (const Entry& other : g_entries) {
            sameName += other.name == e.name;
        }
        choices.push_back(sameName > 1 ? e.name + " (" + ModTitle(e.owner) + ")" : e.name);
    }

    g_options.reserve(1 + wx::kMainSlots); // pointers into it are handed out
    OptionEntry header = {};
    header.label = "Trooper wheel";
    header.api.structSize = sizeof(DK2ML_Option);
    header.api.type = DK2ML_OPTION_HEADER;
    g_options.push_back(header);

    for (int s = 0; s < wx::kMainSlots; ++s) {
        OptionEntry o = {};
        o.label = "Main slot " + std::to_string(s + 1);
        o.tooltip = "Which mod button the trooper wheel shows here. The rest go behind its ... button.";
        o.choices = choices;
        o.api.structSize = sizeof(DK2ML_Option);
        o.api.type = DK2ML_OPTION_CHOICE;
        o.api.value = &g_pickValues[s];
        o.api.onChange = OnPickChanged;
        o.api.user = reinterpret_cast<void*>(static_cast<intptr_t>(s));
        g_options.push_back(o);
    }
    for (OptionEntry& o : g_options) {
        for (const std::string& c : o.choices) {
            o.choicePointers.push_back(c.c_str());
        }
        o.api.label = o.label.c_str();
        o.api.tooltip = o.tooltip.c_str();
        o.api.format = "";
        o.api.choices = o.choicePointers.empty() ? nullptr : o.choicePointers.data();
        o.api.choiceCount = static_cast<int>(o.choicePointers.size());
    }
}

// --- attaching (once per GUI load, at the first open) ---

void MoreClicked(void*, float, float, void*); // below
void Clicked(void*, float, float, void* user);

bool AttachEntry(Entry& e, int id, void* menu)
{
    if (!e.inDocument || e.faulted) {
        return false;
    }
    e.container = Gui_Find(nullptr, wx::ContainerName(id).c_str());
    bool ok = e.container && Gui_AddChild(menu, e.container) == DK2ML_OK;
    for (size_t k = 0; ok && k < e.states.size(); ++k) {
        void* look = Gui_Find(e.container, wx::StateName(id, static_cast<int>(k)).c_str());
        ok = look != nullptr;
        if (ok && e.states[k].clickable) {
            ok = Gui_SetCallback(e.owner, look, static_cast<int>(kit.eventClick), Clicked, &e) == DK2ML_OK;
        }
        e.looks.push_back(look);
    }
    if (!ok) {
        LogF("%ls: couldn't attach its wheel button %s; it isn't shown", Log_ModuleName(e.owner).c_str(),
             e.key.c_str());
        if (e.container && Gui_IsShown(e.container)) {
            Gui_Show(e.container, 0);
        }
        e.failed = true;
    }
    return ok;
}

// Order: backings, buttons, "...": later children draw on top and get the cursor first, so a backing covers the ring
// under the panel but none of the buttons.
bool Attach()
{
    if (g_ui.wired || g_ui.gaveUp) {
        return g_ui.wired;
    }
    void* menu = Gui_Find(nullptr, wx::kMenu);
    if (!menu) {
        g_ui.gaveUp = true;
        if (!g_loggedGaveUp) {
            g_loggedGaveUp = true;
            LogF("wheel buttons: no %s (a UI mod?); plugins' wheel buttons aren't shown", wx::kMenu);
        }
        return false;
    }
    g_ui.menu = menu;

    int panelMax = g_ui.builtCount - wx::kMainSlots;
    for (int rows = 1; panelMax > 0 && rows <= wx::PanelRows(panelMax); ++rows) {
        int firstCols = rows == 1 ? 1 : wx::kPanelCols;
        int lastCols = rows == 1 ? wx::PanelCols(panelMax) : wx::kPanelCols;
        for (int cols = firstCols; cols <= lastCols; ++cols) {
            void* item = Gui_Find(nullptr, wx::BackingName(rows, cols).c_str());
            if (item && Gui_AddChild(menu, item) == DK2ML_OK) {
                g_ui.backings.push_back({rows, cols, item, false, NAN, NAN});
            }
        }
    }

    int attached = 0;
    for (size_t i = 0; i < g_entries.size(); ++i) {
        attached += AttachEntry(g_entries[i], static_cast<int>(i), menu) ? 1 : 0;
    }

    if (panelMax > 0) {
        void* more = Gui_Find(nullptr, wx::kMore);
        void* closed = more ? Gui_Find(more, wx::kMoreClosed) : nullptr;
        void* open = more ? Gui_Find(more, wx::kMoreOpen) : nullptr;
        bool ok =
            closed && open && Gui_AddChild(menu, more) == DK2ML_OK &&
            Gui_SetCallback(nullptr, closed, static_cast<int>(kit.eventClick), MoreClicked, nullptr) == DK2ML_OK &&
            Gui_SetCallback(nullptr, open, static_cast<int>(kit.eventClick), MoreClicked, nullptr) == DK2ML_OK;
        if (ok) {
            g_ui.more = more;
            g_ui.moreClosed = closed;
            g_ui.moreOpen = open;
        } else {
            LogF("wheel buttons: couldn't attach the ... button; only 3 wheel buttons show per trooper");
        }
    }

    g_ui.wired = true;
    if (!g_loggedAttach) {
        g_loggedAttach = true;
        LogF("wheel buttons: %d attached to %s", attached, wx::kMenu);
    }
    return true;
}

// --- state and layout ---

// The look getState picks for the open wheel's trooper; -1: hidden. Shows it.
void Sync(Entry& e)
{
    if (e.faulted || e.failed || !e.container) {
        e.look = -1;
        return;
    }

    int state = -1;
    if (!CallGetState(e, g_trooper, &state)) {
        Contain(e.owner);
        state = -1;
    }
    if (state < -1 || state >= static_cast<int>(e.states.size())) {
        if (!e.warnedState) {
            e.warnedState = true;
            LogF("%ls: wheel button %s: getState returned %d (it has %zu states); hidden",
                 Log_ModuleName(e.owner).c_str(), e.key.c_str(), state, e.states.size());
        }
        state = -1;
    }

    if (state != e.look) {
        if (e.look >= 0 && e.looks[e.look]) {
            Gui_Show(e.looks[e.look], 0);
        }
        if (state >= 0 && e.looks[state]) {
            Gui_Show(e.looks[state], 1);
        }
        e.look = state;
    }
}

// Whether the panel should grow left / up to stay on screen.
void PanelFlips(int count, bool* flipX, bool* flipY)
{
    *flipX = false;
    *flipY = false;
    void* manager = kit.guiManager ? *kit.guiManager : nullptr;
    if (!wheel.screenOk || !manager || !g_ui.menu || Field<uint32_t>(g_ui.menu, wheel.itemAlign) != 0) {
        return;
    }
    const float* origin = &Field<float>(g_ui.menu, wheel.itemOrigin);
    float halfW = static_cast<float>(Field<int32_t>(manager, wheel.managerWidth)) / 2.0f;
    float halfH = static_cast<float>(Field<int32_t>(manager, wheel.managerHeight)) / 2.0f;
    wx::PanelFlips(origin[0], origin[1], halfW, halfH, count, flipX, flipY);
}

void Relayout()
{
    std::vector<int> visible;
    for (size_t i = 0; i < g_entries.size(); ++i) {
        if (g_entries[i].look >= 0) {
            visible.push_back(static_cast<int>(i));
        }
    }
    std::vector<int> order = wx::Order(visible, g_picks);
    int count = static_cast<int>(order.size());
    bool overflow = count > wx::kMainSlots && g_ui.more;
    int mainCount = overflow ? wx::kMainSlots : std::min(count, wx::kMainSlots);
    int panelCount = overflow ? count - wx::kMainSlots : 0;
    if (!overflow) {
        g_panelOpen = false;
    }

    bool flipX = false, flipY = false;
    if (g_panelOpen) {
        PanelFlips(panelCount, &flipX, &flipY);
    }

    std::vector<bool> placed(g_entries.size(), false);
    for (int i = 0; i < count; ++i) {
        Entry& e = g_entries[order[i]];
        float x, y;
        if (i < mainCount) {
            wx::MainOrigin(i, &x, &y);
        } else if (g_panelOpen && i >= wx::kMainSlots) {
            wx::PanelOrigin(i - wx::kMainSlots, flipX, flipY, &x, &y);
        } else {
            continue; // behind "..." (closed), or past the 3 slots without a "..." button
        }
        Place(e.container, &e.x, &e.y, x, y);
        Show(e.container, &e.shown, true);
        placed[order[i]] = true;
    }
    for (size_t i = 0; i < g_entries.size(); ++i) {
        if (!placed[i]) {
            Show(g_entries[i].container, &g_entries[i].shown, false);
        }
    }

    // "..." and the panel's backing
    if (g_ui.more) {
        float x, y;
        wx::MoreOrigin(&x, &y);
        Place(g_ui.more, &g_ui.moreX, &g_ui.moreY, x, y);
        Show(g_ui.more, &g_ui.moreShown, overflow);
        int look = g_panelOpen ? 1 : 0;
        if (overflow && look != g_ui.moreLook) {
            Gui_Show(g_ui.moreClosed, look == 0 ? 1 : 0);
            Gui_Show(g_ui.moreOpen, look == 1 ? 1 : 0);
            g_ui.moreLook = look;
        }
    }
    int rows = wx::PanelRows(panelCount);
    int cols = rows > 1 ? wx::kPanelCols : wx::PanelCols(panelCount);
    for (Ui::Backing& b : g_ui.backings) {
        bool show = g_panelOpen && b.rows == rows && b.cols == cols;
        if (show) {
            float x, y;
            wx::BackingOrigin(panelCount, flipX, flipY, &x, &y);
            Place(b.item, &b.x, &b.y, x, y);
        }
        Show(b.item, &b.shown, show);
    }
}

void SyncAll()
{
    for (Entry& e : g_entries) {
        Sync(e);
    }
    Relayout();
}

void Clicked(void*, float, float, void* user)
{
    Entry& e = *static_cast<Entry*>(user);
    if (e.faulted || g_trooper == 0) {
        return;
    }
    e.onClick(g_trooper, e.user); // a crash here is GuiThunks.cpp's to contain
    SyncAll();
}

void MoreClicked(void*, float, float, void*)
{
    g_panelOpen = !g_panelOpen;
    Relayout();
}

void LogLegacyOnce()
{
    if (g_loggedLegacy || g_ui.checkedLegacy || !g_ui.menu) {
        return;
    }
    g_ui.checkedLegacy = true; // once per GUI load: their own hooks have attached them by the first open frame
    for (const char* name : wx::kLegacyItems) {
        void* item = Gui_Find(nullptr, name);
        if (item && Gui_Parent(item) == g_ui.menu && Gui_IsShown(item)) {
            g_loggedLegacy = true;
            LogF("wheel buttons: %s is an older plugin build's own wheel toggle and may overlap the shared slots; "
                 "update that mod",
                 name);
            return;
        }
    }
}

// --- the hook ---

int OpenPre(DK2ML_Regs* r, void*)
{
    const char* wp = reinterpret_cast<const char*>(r->rdx);
    uint32_t trooper = wp ? *reinterpret_cast<const uint32_t*>(wp + wheel.wpAction + wheel.actionOwner) : 0;
    if (trooper != g_trooper) {
        g_panelOpen = false;
    }
    g_trooper = trooper;
    return DK2ML_CALL_ORIGINAL;
}

// Runs again for each nested build (ui-improvements' one-page wheel builds a menu up to 3 times per open): idempotent.
void OpenPost(DK2ML_Regs*, void*)
{
    if (!Attach()) {
        return;
    }
    g_wasShown = true;
    SyncAll();
}

} // namespace

void Wheel_SetOpen(bool open)
{
    g_open = open;
}

void Wheel_SetCrashCallback(void (*onCrash)(HMODULE owner))
{
    g_onCrash = onCrash;
}

DK2ML_Status Wheel_Add(HMODULE owner, const DK2ML_WheelButton* button)
{
    std::wstring who = Log_ModuleName(owner);
    DK2ML_WheelButton copy;
    std::vector<wx::State> states;
    if (!g_open) {
        LogF("%ls: AddWheelButton after DK2ML_PluginInit returned, ignored (add buttons in init)", who.c_str());
        return DK2ML_ERROR;
    }
    if (const char* error = wx::Check(button, &copy, &states)) {
        LogF("%ls: AddWheelButton \"%s\" ignored: %s", who.c_str(), wx::CopyText(copy.key).c_str(), error);
        return DK2ML_ERROR;
    }
    int taken = FindKey(copy.key);
    if (taken >= 0) {
        LogF("%ls: AddWheelButton \"%s\" ignored: %ls already uses that key", who.c_str(), copy.key,
             Log_ModuleName(g_entries[taken].owner).c_str());
        return DK2ML_ERROR;
    }
    if (static_cast<int>(g_entries.size()) >= wx::kMaxButtons) {
        LogF("%ls: AddWheelButton \"%s\" ignored: %d wheel buttons already", who.c_str(), copy.key, wx::kMaxButtons);
        return DK2ML_ERROR;
    }

    Entry e = {};
    e.owner = owner;
    e.key = copy.key;
    e.name = wx::CopyText(copy.name);
    e.states = states;
    e.getState = copy.getState;
    e.onClick = copy.onClick;
    e.user = copy.user;
    e.look = -1;
    e.x = e.y = NAN;

    AcquireSRWLockExclusive(&g_lock);
    g_entries.push_back(e);
    ReleaseSRWLockExclusive(&g_lock);

    LogF("%ls: wheel button %s added (%zu state%s)", who.c_str(), e.key.c_str(), e.states.size(),
         e.states.size() == 1 ? "" : "s");
    return DK2ML_OK;
}

bool Wheel_Wanted()
{
    for (const Entry& e : g_entries) {
        if (!e.faulted) {
            return true;
        }
    }
    return false;
}

void Wheel_FaultOwner(HMODULE owner)
{
    AcquireSRWLockShared(&g_lock);
    for (Entry& e : g_entries) {
        if (e.owner == owner) {
            e.faulted = true;
        }
    }
    ReleaseSRWLockShared(&g_lock);
}

void Wheel_Init(bool menuReady)
{
    if (g_entries.empty()) {
        return;
    }
    ReadPicks();
    BuildOptions();

    std::string keys;
    for (const Entry& e : g_entries) {
        keys += (keys.empty() ? "" : ", ") + e.key;
    }
    std::string picks;
    for (int s = 0; s < wx::kMainSlots; ++s) {
        if (!g_pickKeys[s].empty()) {
            picks += (picks.empty() ? "" : ", ") + std::string("slot") + std::to_string(s + 1) + "=" + g_pickKeys[s] +
                     (g_picks[s] < 0 ? " (not added this time)" : "");
        }
    }
    LogF("wheel buttons: %s%s%s", keys.c_str(), picks.empty() ? "" : "; picked: ", picks.c_str());

    ResolveWheel();
    if (!wheel.ok) {
        LogF("wheel buttons: not available in this game build (names above): plugins' wheel buttons aren't shown");
        return;
    }
    if (!menuReady) {
        LogF(
            "wheel buttons: not available without the Modloader menu (see above): plugins' wheel buttons aren't shown");
        return;
    }
    if (!wheel.screenOk) {
        LogF("wheel buttons: the ... panel can't move to stay on screen in this build (names above)");
    }
    g_menuReady = true;
    g_hooked = GameHooks_Install(wheel.openWaypointMenu, OpenPre, OpenPost, "GameGUI::OpenWaypointMenu");
}

std::string Wheel_BuildItems()
{
    std::vector<wx::Button> buttons;
    int built = 0;
    for (size_t i = 0; i < g_entries.size(); ++i) {
        Entry& e = g_entries[i];
        e.inDocument = g_menuReady && !e.faulted;
        if (e.inDocument) {
            buttons.push_back({static_cast<int>(i), e.states});
            ++built;
        }
    }
    g_ui.builtCount = built;
    return wx::Items(buttons);
}

void Wheel_OnFrame()
{
    if (!g_hooked || !g_ui.wired || !g_ui.menu) {
        return;
    }
    if (!Gui_IsShown(g_ui.menu)) {
        if (g_wasShown) {
            g_wasShown = false;
            g_panelOpen = false; // closed with the wheel
            g_trooper = 0;
        }
        return;
    }
    g_wasShown = true;
    SyncAll();
    LogLegacyOnce();
}

void Wheel_OnGuiLoadBegin()
{
    // a GUI reload makes new items: found and attached again at the next open
    int built = g_ui.builtCount;
    g_ui = Ui{};
    g_ui.builtCount = built;
    g_panelOpen = false;
    g_wasShown = false;
    g_trooper = 0;
    for (Entry& e : g_entries) {
        e.container = nullptr;
        e.looks.clear();
        e.failed = false;
        e.look = -1;
        e.shown = false;
        e.x = e.y = NAN;
    }
}

std::vector<OptionEntry*> Wheel_ScreenOptions()
{
    std::vector<OptionEntry*> out;
    for (OptionEntry& o : g_options) {
        out.push_back(&o);
    }
    return out;
}

int Wheel_ButtonCount()
{
    return static_cast<int>(g_entries.size());
}
