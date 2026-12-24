// Whether the game runs in an AppContainer (DoorKickers2_sandbox.exe, since 1.16).
#include "Loader.h"

#include <shellapi.h>

namespace {

// Asks the token: the launcher's DK2_SANDBOX variable could be set by anything.
bool TokenIsContained()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    DWORD contained = 0;
    DWORD size = 0;
    bool ok = GetTokenInformation(token, TokenIsAppContainer, &contained, sizeof(contained), &size) != 0;
    CloseHandle(token);
    return ok && contained != 0;
}

} // namespace

bool Sandbox_Active()
{
    static const bool active = TokenIsContained();
    return active;
}

bool Sandbox_Launch(const std::wstring& launcher, const std::wstring& gameDir)
{
    SHELLEXECUTEINFOW info = {};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI; // finish before returning: the caller exits right after
    info.lpVerb = L"open";
    info.lpFile = launcher.c_str();
    info.lpDirectory = gameDir.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        LogF("cannot start %ls (error %lu)", launcher.c_str(), GetLastError());
        return false;
    }
    return true;
}
