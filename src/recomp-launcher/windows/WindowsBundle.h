#pragma once
#include <windows.h>
#include <filesystem>
#include <string>

namespace bundle {
std::filesystem::path executable();
std::wstring quote(const std::wstring& argument);
// An empty mode opens the location dialog. Cancelling returns an empty path.
std::filesystem::path install(const std::wstring& mode = {}, const std::filesystem::path& folder = {});
void open_launcher(const std::filesystem::path& exe, const std::filesystem::path& disc = {});
// Where a Standard installation is registered in the Windows account, and its launcher's window class (also the name of
// its one-window lock). <env>_TEST_ACCOUNT (env in release/game.json), a folder, moves the registration, the Start menu shortcut, the account's saves
// and the window's names aside, so tests never touch the player's own installation or its open launcher.
std::filesystem::path test_account();
std::wstring registry_key();
std::wstring window_class();
}
