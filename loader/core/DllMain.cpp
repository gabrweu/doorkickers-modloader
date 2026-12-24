// dk2ml.dll, loaded by the dbghelp.dll stub (proxy/ProxyMain.cpp) before the exe's entry point.
//
// DllMain runs under the loader lock, so it only hooks the entry point. The detour loads symbols and plugins on the
// main thread before any game code runs.
#include "Loader.h"

#include <malloc.h> // _resetstkoflw

#include "MinHook.h"

namespace {

using EntryFn = int(WINAPI*)();
EntryFn g_originalEntry = nullptr;

std::wstring GameDir()
{
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring dir(path);
    return dir.substr(0, dir.find_last_of(L'\\') + 1);
}

// CreateMiniDump: the game's top-level filter, made irreplaceable by WinMain. Runs on the crashing thread before the
// game's dump and message.
int CrashHandlerPre(DK2ML_Regs* regs, void*)
{
    CrashReport_Write(reinterpret_cast<const EXCEPTION_POINTERS*>(regs->rcx));
    return DK2ML_CALL_ORIGINAL;
}

// target: null if this build has no CreateMiniDump.
bool InstallCrashHook(void* target, HMODULE self)
{
    if (!target) {
        return false;
    }
    if (SafeHook_Create(target, CrashHandlerPre, nullptr, nullptr, self) != DK2ML_OK) {
        return false;
    }
    return SafeHook_SetEnabled(target, self, true) > 0;
}

void HookCrashHandler()
{
    std::wstring reportDir = Loader_DataDir();
    if (reportDir.empty()) {
        return;
    }
    CrashReport_Init(reportDir);
    CrashReport_SetHelpers({Symbols_DescribeTry, Plugins_CrashOwner, Plugins_CrashMods});

    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&HookCrashHandler), &self);
    void* target = Symbols_Resolve("CreateMiniDump");
    if (InstallCrashHook(target, self)) {
        Symbols_WarnIfShared(target, "loader");
        LogF("crash reports: on (%lsdk2ml-crash-*.log)", reportDir.c_str());
    } else {
        LogF("crash reports: off, the game's crash handler (CreateMiniDump) isn't available in this game build");
    }
}

const std::wstring kLogShown =
    L"%LOCALAPPDATA%\\KillHouseGames\\DoorKickers2\\dk2ml\\dk2ml.log"; // as players can open it

// Returns if the player continues without plugins. ExitProcess is safe here: no plugin or game code has run yet.
void AskAboutSandbox(const std::wstring& gameDir)
{
    std::wstring launcher = gameDir + L"DoorKickers2_sandbox.exe";
    for (;;) {
        bool launcherExists = GetFileAttributesW(launcher.c_str()) != INVALID_FILE_ATTRIBUTES;
        switch (Consent_PromptUnsandboxed(launcherExists)) {
        case SandboxChoice::Continue: LogF("player chose Continue at the sandbox prompt"); return;
        case SandboxChoice::Quit: LogF("player chose Quit at the sandbox prompt: closing the game"); ExitProcess(0);
        case SandboxChoice::OpenSandbox:
            LogF("player chose Sandbox at the sandbox prompt: starting %ls", launcher.c_str());
            if (Sandbox_Launch(launcher, gameDir)) {
                ExitProcess(0);
            }
            break;
        }

        std::wstring text =
            L"Windows couldn't start the sandboxed game:\n" + launcher + L"\n\nDetails are in " + kLogShown;
        MessageBoxW(nullptr, text.c_str(), L"Door Kickers 2 - Modloader",
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    }
}

// Outside the game's sandbox plugins would have full access to the PC, and a sandboxed mod can write to the local mod
// folders, which load without asking. So none load there unless its dk2ml.ini, which the sandbox can't write, says so.
bool PluginsMayRun(const std::wstring& gameDir, const std::wstring& ini)
{
    if (Sandbox_Active()) {
        LogF("sandbox: on");
        return true;
    }
    if (GetPrivateProfileIntW(L"loader", L"allow_unsandboxed", 0, ini.c_str()) != 0) {
        LogF("WARNING: not in the sandbox (allow_unsandboxed=1): plugins have full access to this PC");
        return true;
    }

    LogF("not in the sandbox: no plugins loaded. Start DoorKickers2_sandbox.exe to use them (developers: "
         "allow_unsandboxed=1 under [loader] in %ls)",
         ini.c_str());
    if (Plugins_AnyEnabled(gameDir)) {
        AskAboutSandbox(gameDir);
    }
    return false;
}

__declspec(noinline) void StartLoader()
{
    std::wstring gameDir = GameDir();
    std::wstring ini = Loader_IniPath();
    if (ini.empty()) {
        LogF("%%LOCALAPPDATA%% is unknown: no plugins loaded");
        return;
    }
    Consent_EnsureIni(ini, Sandbox_Active()); // the release ships no dk2ml.ini
    LogF("settings: %ls", ini.c_str());

    if (GetPrivateProfileIntW(L"loader", L"enabled", 1, ini.c_str()) == 0) {
        LogF("disabled in dk2ml.ini (enabled=0)");
    } else if (!PluginsMayRun(gameDir, ini)) {
        return;
    } else if (Symbols_Init(gameDir, GetModuleHandleW(nullptr))) {
        HookCrashHandler();
        Plugins_LoadAll(gameDir);
        GameHooks_Init();
        Plugins_LogSharedHooks();
    } else {
        LogF("symbols unavailable, no plugins loaded");
    }
}

// No destructors in here (__try).
bool StartLoaderContained(DWORD* code)
{
    __try {
        StartLoader();
        return true;
    } __except (*code = GetExceptionCode(), EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int WINAPI EntryDetour()
{
    std::wstring logDir = Loader_DataDir();
    if (!logDir.empty()) {
        LogOpen(logDir + L"dk2ml.log");
    }
    LogF("Door Kickers 2 Modloader %s, api v%d", DK2ML_VERSION, DK2ML_API_VERSION);

    // A loader fault here starts the game unmodded. Plugin init crashes are contained in Plugins.cpp; a plugin's
    // DllMain crash lands here.
    DWORD code = 0;
    if (!StartLoaderContained(&code)) {
        if (code == EXCEPTION_STACK_OVERFLOW) {
            _resetstkoflw();
        }
        // Includes the entry point hook: safe, since this detour is running and the trampoline stays valid.
        MH_DisableHook(MH_ALL_HOOKS);
        LogF("the loader crashed while starting (exception 0x%08lX): plugins are off for this session", code);
        std::wstring text = L"The Modloader ran into an error while starting, so plugins are off for this "
                            L"session. The game itself starts normally.\n\n"
                            L"The last plugin named in the log may be the cause:\n" +
                            kLogShown;
        MessageBoxW(nullptr, text.c_str(), L"Door Kickers 2 - Modloader",
                    MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    }
    return g_originalEntry();
}

void* ExeEntryPoint()
{
    auto* base = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    return base + nt->OptionalHeader.AddressOfEntryPoint;
}

bool HookEntryPoint(void* entry)
{
    if (MH_Initialize() != MH_OK) {
        return false;
    }
    MH_STATUS created =
        MH_CreateHook(entry, reinterpret_cast<void*>(&EntryDetour), reinterpret_cast<void**>(&g_originalEntry));
    if (created != MH_OK) {
        return false;
    }
    return MH_EnableHook(entry) == MH_OK;
}

} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) {
        return TRUE;
    }

    DisableThreadLibraryCalls(instance);

    // For Symbols.cpp. The stub already loaded it; this takes a reference.
    if (!RealDbghelp_Load()) {
        OutputDebugStringA("[dk2ml] cannot load System32\\dbghelp.dll, no symbols\n");
    }

    // only in the game (the stub checks this too)
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* name = wcsrchr(exe, L'\\');
    if (!name || _wcsicmp(name + 1, L"DoorKickers2.exe") != 0) {
        return TRUE;
    }

    if (!HookEntryPoint(ExeEntryPoint())) {
        OutputDebugStringA("[dk2ml] failed to hook exe entry point, mod loader inactive\n");
    }
    return TRUE;
}
