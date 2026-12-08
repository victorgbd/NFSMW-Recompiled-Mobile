// nfsmw - UWP launcher (Xbox One developer mode, and the UWP build on PC).
//
// Before the game starts: choose the disc image (or the extracted folder) and the main graphics settings.
// Works with the mouse and keyboard, and with the gamepad through the navigation keys that
// windowed_app_context_uwp.cpp makes out of the gamepad buttons.
//
// Where the game can be:
//   - in LocalState (the app's own folder: always readable);
//   - on a USB drive or another disk. A UWP app cannot open files there with CreateFileW. It gets there in two ways:
//       1. the *FromApp file functions, which go through the broker and honor broadFileSystemAccess (PC, once
//          the user allows file system access; Xbox does not support it);
//       2. a StorageFile: from the removable devices folder (removableStorage capability + the .iso file type in
//          the manifest) or from the system file picker. Its Win32 HANDLE comes from IStorageItemHandleAccess,
//          and the SDK asks for it through rex::filesystem::SetUwpFileOpener when it maps the image.
//     The choice is kept in the FutureAccessList, so the next launch can open it again without asking.
//
// The choice and the "start directly" option are kept in LocalState\lanzador.txt; the graphics settings, in
// nfsmw.toml like the F4 menu.

#pragma once

#include <filesystem>
#include <functional>

struct ImFontAtlas;

namespace rex::ui {
class ImGuiDrawer;
class WindowedAppContext;
}  // namespace rex::ui

namespace nfsmw::lanzador {

// From OnConfigureFonts: a large font for the TV (Segoe UI if the system has it). Optional.
void CargarFuente(ImFontAtlas* atlas);

// Shows the launcher. When the player starts the game, calls jugar(game_root) on the UI thread, with the
// dialog already closed. sugerido: the game_data_root the app already found (LocalState\game_root), if any.
void Mostrar(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext& contexto,
             const std::filesystem::path& datos_usuario, const std::filesystem::path& config,
             const std::filesystem::path& sugerido, std::function<void(const std::filesystem::path&)> jugar);

}  // namespace nfsmw::lanzador
