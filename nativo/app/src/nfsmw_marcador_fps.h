#pragma once

// FPS AND FRAMETIME MARKER
//
// A small box in the top-left corner, over the game, with the game's fps, the average and worst frame time
// of the last second, and a graph of the last 120 frames. It is meant for the Xbox One, where there is no
// console overlay to measure with, but it works wherever there is an ImGui drawer.
//
// WHAT IT MEASURES: the game's frames, one per Swap (g_nfsmw_instantes_fotograma, nfsmw_d3d_trace.cpp),
// not how often the UI repaints. With the box open the UI thread repaints at its own pace (60 Hz on UWP),
// which has nothing to do with the game's rate.
//
// ON AND OFF: nfsmw_marcador_fps (the launcher offers it under Graficos), F2 while playing, and View + X on
// the Xbox controller (windowed_app_context_uwp.cpp turns it into F2). F2 does not save the setting.
//
// COST: while it is open the UI thread draws one more ImGui window every repaint. Small, but not zero on the
// Jaguar: it is off by default.

namespace rex::ui {
class ImGuiDrawer;
}

namespace nfsmw::marcador {

// Registers F2 (call once the ImGui drawer exists, from the UI thread).
void RegistrarTecla(rex::ui::ImGuiDrawer* drawer);

// Opens the box if nfsmw_marcador_fps is on. From the UI thread, when the game starts.
void AplicarAjuste(rex::ui::ImGuiDrawer* drawer);

// Closes it (before the ImGui drawer goes away).
void Cerrar();

}  // namespace nfsmw::marcador
