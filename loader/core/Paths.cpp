// Where the loader keeps its files. Everything is under %LOCALAPPDATA%\KillHouseGames: the game's sandbox can't write to
// the game folder.
#include "Loader.h"

#include <shlobj.h>

namespace {

// %LOCALAPPDATA%\KillHouseGames\, or "". In the sandbox Windows redirects it to the AppContainer's own folder, where
// the launcher links only DoorKickers2\ to the real one.
std::wstring KillHouseDir()
{
    PWSTR localAppData = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
        dir = std::wstring(localAppData) + L"\\KillHouseGames\\";
    }
    CoTaskMemFree(localAppData);
    return dir;
}

} // namespace

std::wstring Plugins_SaveDir()
{
    std::wstring dir = KillHouseDir();
    return dir.empty() ? dir : dir + L"DoorKickers2\\";
}

std::wstring Loader_DataDir()
{
    std::wstring parent = KillHouseDir();
    if (parent.empty()) {
        return L"";
    }
    // the game hasn't made its folders yet on its first start
    std::wstring save = parent + L"DoorKickers2\\";
    std::wstring dir = save + L"dk2ml\\";
    for (const std::wstring& d : {parent, save, dir}) {
        CreateDirectoryW(d.c_str(), nullptr);
    }
    return dir;
}

std::wstring Loader_IniPath()
{
    std::wstring data = Loader_DataDir();
    if (data.empty()) {
        return L"";
    }
    return (Sandbox_Active() ? data : KillHouseDir()) + L"dk2ml.ini";
}

const wchar_t* Loader_IniShown(bool sandboxed)
{
    return sandboxed ? L"%LOCALAPPDATA%\\KillHouseGames\\DoorKickers2\\dk2ml\\dk2ml.ini"
                     : L"%LOCALAPPDATA%\\KillHouseGames\\dk2ml.ini";
}
