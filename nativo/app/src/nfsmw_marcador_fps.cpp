// FPS and frametime marker: see nfsmw_marcador_fps.h.

#include "nfsmw_marcador_fps.h"

#include "nfsmw_carga.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/keybinds.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

REXCVAR_DEFINE_BOOL(nfsmw_marcador_fps, false, "Graficos",
                    "Marcador de FPS y frametime en la esquina (F2 lo abre y lo cierra mientras se juega; en el "
                    "mando de Xbox, Vista + X)");

REXCVAR_DEFINE_BOOL(nfsmw_marcador_cpu_gpu, true, "Graficos",
                    "En el marcador de FPS, tambien el uso de CPU (total y los hilos mas cargados) y de GPU");

extern std::atomic<uint64_t> g_nfsmw_fotogramas_juego;
extern std::atomic<int64_t> g_nfsmw_instantes_fotograma[256];

namespace nfsmw::marcador {
namespace {

constexpr int kGrafica = 120;  // frames in the graph

int64_t AhoraNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The frame rate the game aims for: nfsmw_limite_fps (30, 60...; "sin_limite" counts as 60). The colours are
// relative to it, so that a steady 30 with the 30 limit is green.
double Objetivo() {
  const std::string limite = rex::cvar::GetFlagByName("nfsmw_limite_fps");
  const double n = std::atof(limite.c_str());
  return n >= 10.0 ? n : 60.0;
}

class Marcador final : public rex::ui::ImGuiDialog {
 public:
  explicit Marcador(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    Medir();
    const float escala = std::clamp(io.DisplaySize.y / 1080.0f, 0.6f, 2.0f);
    // 3 % in from the corner: some TVs crop the edges of the picture (overscan).
    const float margen = 0.03f * io.DisplaySize.y;
    ImGui::SetNextWindowPos(ImVec2(margen, margen), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.55f);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * escala, 6.0f * escala));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * escala);
    if (ImGui::Begin("##marcador_fps", nullptr, kFlags)) {
      // The app's font if it added one (the launcher's Segoe UI on UWP), not ImGui's pixel font.
      const ImVector<ImFont*>& fuentes = io.Fonts->Fonts;
      ImFont* const fuente = fuentes.Size > 1 ? fuentes.back() : nullptr;
      ImGui::PushFont(fuente, 24.0f * escala);
      const double objetivo = Objetivo();
      const ImVec4 color = fps_ >= objetivo * 0.95   ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f)
                           : fps_ >= objetivo * 0.75 ? ImVec4(1.0f, 0.85f, 0.3f, 1.0f)
                                                     : ImVec4(1.0f, 0.4f, 0.35f, 1.0f);
      ImGui::TextColored(color, "%.0f fps", fps_);
      ImGui::SameLine();
      ImGui::Text("%.1f ms", media_ms_);
      ImGui::PushFont(fuente, 18.0f * escala);
      ImGui::TextDisabled("max %.1f ms   1%% bajo %.0f fps", max_ms_, bajo_fps_);
      // Frame times, oldest on the left. The scale goes up to twice the target frame time (or the worst
      // frame, if it is longer), so the target sits in the middle.
      const float tope = std::max(float(2000.0 / objetivo), max_grafica_ms_);
      ImGui::PlotLines("##ft", grafica_.data(), kGrafica, 0, nullptr, 0.0f, tope,
                       ImVec2(220.0f * escala, 40.0f * escala));
      // Line at the target frame time.
      const ImVec2 a = ImGui::GetItemRectMin();
      const ImVec2 b = ImGui::GetItemRectMax();
      const float y = b.y - (b.y - a.y) * float(1000.0 / objetivo) / tope;
      ImGui::GetWindowDrawList()->AddLine(ImVec2(a.x, y), ImVec2(b.x, y), IM_COL32(255, 255, 255, 70));
      if (REXCVAR_GET(nfsmw_marcador_cpu_gpu)) {
        DibujarCarga(fuente, escala);
      }
      ImGui::PopFont();
      ImGui::PopFont();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
  }

 private:
  // Green up to 70 %, yellow up to 90 %, red above: a resource near 100 % is what limits the frame rate.
  static ImVec4 ColorCarga(float porcentaje) {
    return porcentaje < 70.0f   ? ImVec4(0.45f, 0.95f, 0.45f, 1.0f)
           : porcentaje < 90.0f ? ImVec4(1.0f, 0.85f, 0.3f, 1.0f)
                                : ImVec4(1.0f, 0.4f, 0.35f, 1.0f);
  }

  void DibujarCarga(ImFont* fuente, float escala) {
    ImGui::Spacing();
    ImGui::PushFont(fuente, 20.0f * escala);
    if (carga_.cpu_valida) {
      ImGui::TextColored(ColorCarga(carga_.cpu_total), "CPU %.0f %%", carga_.cpu_total);
      ImGui::SameLine();
      ImGui::TextDisabled("%.1f de %u nucleos", carga_.nucleos_usados, carga_.nucleos);
    } else {
      ImGui::TextDisabled("CPU: midiendo");
    }
    ImGui::PopFont();
    // The busiest threads, as percent of one core.
    for (const carga::Hilo& h : carga_.hilos) {
      ImGui::TextColored(ColorCarga(h.porcentaje), "%3.0f %%", h.porcentaje);
      ImGui::SameLine();
      ImGui::TextDisabled("%.28s", h.nombre.c_str());
    }
    ImGui::PushFont(fuente, 20.0f * escala);
    if (carga_.gpu_valida) {
      ImGui::TextColored(ColorCarga(carga_.gpu), "GPU %.0f %%", carga_.gpu);
      if (fps_ > 0.0 && carga_.intervalo_ns > 0.0) {
        // Busy ms per game frame in the interval.
        const double fotogramas = fps_ * carga_.intervalo_ns / 1e9;
        ImGui::SameLine();
        ImGui::TextDisabled("%.1f ms/fotograma", carga_.gpu_ns / 1e6 / std::max(1.0, fotogramas));
      }
    } else {
      ImGui::TextDisabled("GPU: sin medida con este renderizador");
    }
    ImGui::PopFont();
  }

  // The graph follows every frame; the numbers change twice a second, so they can be read.
  void Medir() {
    const uint64_t total = g_nfsmw_fotogramas_juego.load(std::memory_order_acquire);
    const int64_t ahora = AhoraNs();
    const int disponibles = int(std::min<uint64_t>(total, 255));
    // Frame times of the last frames, newest first.
    std::array<float, 255> tiempos{};
    int n = 0;
    int64_t posterior = 0;
    for (int k = 0; k < disponibles; ++k) {
      const int64_t t = g_nfsmw_instantes_fotograma[(total - 1 - k) & 255].load(std::memory_order_relaxed);
      if (k > 0) {
        const int64_t d = posterior - t;
        if (d <= 0 || d > 5'000'000'000) {
          break;  // a slot being rewritten, or a pause of more than 5 s
        }
        tiempos[n++] = float(double(d) / 1e6);
      }
      posterior = t;
    }
    // Graph: the newest kGrafica on the right.
    max_grafica_ms_ = 0.0f;
    for (int i = 0; i < kGrafica; ++i) {
      const int k = kGrafica - 1 - i;
      grafica_[i] = k < n ? tiempos[k] : 0.0f;
      max_grafica_ms_ = std::max(max_grafica_ms_, grafica_[i]);
    }

    if (ahora - ultimo_calculo_ < 500'000'000) {
      return;
    }
    ultimo_calculo_ = ahora;
    if (REXCVAR_GET(nfsmw_marcador_cpu_gpu)) {
      carga_ = medidor_.Medir(3);
    }
    const int64_t ultimo = disponibles > 0
                               ? g_nfsmw_instantes_fotograma[(total - 1) & 255].load(std::memory_order_relaxed)
                               : 0;
    if (n == 0 || ahora - ultimo > 1'000'000'000) {
      // Nothing presented in the last second (loading, or stopped).
      fps_ = 0.0;
      media_ms_ = max_ms_ = 0.0;
      bajo_fps_ = 0.0;
      return;
    }
    // The last second of frames.
    double suma = 0.0;
    double peor = 0.0;
    int m = 0;
    while (m < n && suma < 1000.0) {
      suma += tiempos[m];
      peor = std::max(peor, double(tiempos[m]));
      ++m;
    }
    media_ms_ = suma / m;
    fps_ = 1000.0 / media_ms_;
    max_ms_ = peor;
    // 1 % low over everything held (up to 255 frames): the average of the slowest 1 % (at least one frame).
    std::array<float, 255> orden = tiempos;
    std::sort(orden.begin(), orden.begin() + n, [](float x, float y) { return x > y; });
    const int lentos = std::max(1, n / 100);
    double suma_lentos = 0.0;
    for (int i = 0; i < lentos; ++i) {
      suma_lentos += orden[i];
    }
    bajo_fps_ = 1000.0 / (suma_lentos / lentos);
  }

  carga::Medidor medidor_;
  carga::Muestra carga_;
  std::array<float, kGrafica> grafica_{};
  float max_grafica_ms_ = 0.0f;
  int64_t ultimo_calculo_ = 0;
  double fps_ = 0.0;
  double media_ms_ = 0.0;
  double max_ms_ = 0.0;
  double bajo_fps_ = 0.0;
};

std::unique_ptr<Marcador> g_marcador;

}  // namespace

void RegistrarTecla(rex::ui::ImGuiDrawer* drawer) {
  if (!drawer) {
    return;
  }
  rex::ui::RegisterBind("bind_marcador_fps", "F2", "Marcador de FPS y frametime", [drawer] {
    if (g_marcador) {
      g_marcador.reset();
    } else {
      g_marcador = std::make_unique<Marcador>(drawer);
    }
  });
}

void AplicarAjuste(rex::ui::ImGuiDrawer* drawer) {
  if (drawer && REXCVAR_GET(nfsmw_marcador_fps) && !g_marcador) {
    g_marcador = std::make_unique<Marcador>(drawer);
    REXLOG_INFO("[marcador] fps y frametime en pantalla (F2 / Vista + X lo cierra)");
  }
}

void Cerrar() { g_marcador.reset(); }

}  // namespace nfsmw::marcador
