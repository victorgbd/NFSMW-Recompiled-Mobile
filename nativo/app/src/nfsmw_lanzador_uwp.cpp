// nfsmw - UWP launcher: see nfsmw_lanzador_uwp.h.

#include "nfsmw_lanzador_uwp.h"

#include "nfsmw_partidas_uwp.h"
#include "nfsmw_textos_uwp.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/ui/image_decode.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/overlay/settings_overlay.h>
#include <rex/ui/windowed_app_context.h>

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <windows.h>
#include <fileapifromapp.h>
#include <windowsstoragecom.h>

#include <unknwn.h>  // before winrt/base.h: classic COM interfaces through as<>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.AccessCache.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.h>

namespace nfsmw::lanzador {

namespace fs = std::filesystem;
namespace wf = winrt::Windows::Foundation;
namespace wst = winrt::Windows::Storage;
namespace tx = nfsmw::textos;
using tx::Id;
using tx::Texto;

namespace {

// Name of the entry in the FutureAccessList for the chosen image.
constexpr wchar_t kTokenJuego[] = L"juego";

ImFont* g_fuente = nullptr;
// The ImGui drawer has no dynamic fonts (no RendererHasTextures): each size is its own font in the atlas, or the
// text would be a scaled bitmap. At 1080p (the Xbox) they are drawn at exactly these sizes.
ImFont* g_fuente_titulo = nullptr;   // 52 px, bold when the system has it
ImFont* g_fuente_pequena = nullptr;  // 22 px
constexpr float kTamanoFuente = 28.0f;
constexpr float kTamanoTitulo = 52.0f;
constexpr float kTamanoPequena = 22.0f;
// The game has started: the launcher is gone, and the fonts are made again without the glyphs of its texts
// (Japanese, Korean or Chinese ones take tens of MB). Only the FPS counter uses them then, in Latin letters.
bool g_solo_latin = false;

void Fuente(ImFont* fuente, float tamano) {
  ImGui::PushFont(fuente ? fuente : g_fuente, tamano);
}

std::string VersionPaquete() {
  try {
    const auto v = winrt::Windows::ApplicationModel::Package::Current().Id().Version();
    char texto[48];
    std::snprintf(texto, sizeof(texto), "%u.%u.%u.%u", v.Major, v.Minor, v.Build, v.Revision);
    return texto;
  } catch (const winrt::hresult_error&) {
    return {};
  }
}

// Colours: the olive of the icon, and a brighter yellow-green for what is chosen.
const ImVec4 kAcento(0.78f, 0.83f, 0.30f, 1.0f);
const ImVec4 kAcentoClaro(0.88f, 0.92f, 0.40f, 1.0f);
const ImVec4 kAcentoOscuro(0.62f, 0.67f, 0.20f, 1.0f);
const ImVec4 kTextoSobreAcento(0.06f, 0.06f, 0.03f, 1.0f);
const ImVec4 kPanel(0.035f, 0.04f, 0.025f, 0.80f);
const ImVec4 kBien(0.55f, 0.90f, 0.45f, 1.0f);
const ImVec4 kMal(1.0f, 0.52f, 0.40f, 1.0f);
const ImVec4 kAviso(1.0f, 0.85f, 0.35f, 1.0f);

// A button in the accent colour (Jugar, the chosen tab or option).
bool BotonAcento(const char* texto, const ImVec2& tamano = ImVec2(0, 0)) {
  ImGui::PushStyleColor(ImGuiCol_Button, kAcento);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAcentoClaro);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAcentoOscuro);
  ImGui::PushStyleColor(ImGuiCol_Text, kTextoSobreAcento);
  const bool pulsado = ImGui::Button(texto, tamano);
  ImGui::PopStyleColor(4);
  return pulsado;
}

bool BotonOpcion(const char* texto, bool elegida) {
  return elegida ? BotonAcento(texto) : ImGui::Button(texto);
}

void Seccion(const char* texto) {
  Fuente(g_fuente_pequena, kTamanoPequena * std::clamp(ImGui::GetMainViewport()->Size.y / 1080.0f, 0.55f, 2.0f));
  ImGui::PushStyleColor(ImGuiCol_Text, kAcento);
  ImGui::TextUnformatted(texto);
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

// Wrapped text in the small font, dimmed.
void Nota(float escala, const std::string& texto) {
  Fuente(g_fuente_pequena, kTamanoPequena * escala);
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(texto.c_str());
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

// ----------------------------------------------------------------------------------------------------------
//  StorageFiles the SDK can open (rex::filesystem::SetUwpFileOpener)
// ----------------------------------------------------------------------------------------------------------

std::wstring Clave(const fs::path& ruta) {
  std::wstring clave = fs::path(ruta).make_preferred().wstring();
  for (wchar_t& c : clave) {
    c = wchar_t(std::towlower(c));
  }
  return clave;
}

std::mutex& MutexFicheros() {
  static std::mutex mutex;
  return mutex;
}

std::map<std::wstring, wst::StorageFile>& Ficheros() {
  static std::map<std::wstring, wst::StorageFile> ficheros;
  return ficheros;
}

void RegistrarFichero(const wst::StorageFile& fichero) {
  if (!fichero) {
    return;
  }
  std::lock_guard<std::mutex> cerrojo(MutexFicheros());
  Ficheros().insert_or_assign(Clave(fs::path(std::wstring(fichero.Path()))), fichero);
}

void* Abridor(const wchar_t* ruta, bool escribir) {
  wst::StorageFile fichero{nullptr};
  {
    std::lock_guard<std::mutex> cerrojo(MutexFicheros());
    auto it = Ficheros().find(Clave(fs::path(ruta)));
    if (it == Ficheros().end()) {
      return INVALID_HANDLE_VALUE;
    }
    fichero = it->second;
  }
  try {
    auto acceso = fichero.as<::IStorageItemHandleAccess>();
    HANDLE handle = INVALID_HANDLE_VALUE;
    const HRESULT hr =
        acceso->Create(escribir ? HANDLE_ACCESS_OPTIONS(HAO_READ | HAO_WRITE) : HAO_READ, HSO_SHARE_READ,
                       HO_NONE, nullptr, &handle);
    if (SUCCEEDED(hr) && handle && handle != INVALID_HANDLE_VALUE) {
      return handle;
    }
    REXLOG_WARN("[lanzador] IStorageItemHandleAccess::Create de {} fallo: {:08X}",
                rex::path_to_utf8(fs::path(ruta)), uint32_t(hr));
  } catch (const winrt::hresult_error& e) {
    REXLOG_WARN("[lanzador] no se pudo abrir {} como StorageFile: {:08X}", rex::path_to_utf8(fs::path(ruta)),
                uint32_t(e.code()));
  }
  return INVALID_HANDLE_VALUE;
}

// ----------------------------------------------------------------------------------------------------------
//  Files through the broker
// ----------------------------------------------------------------------------------------------------------

bool Existe(const fs::path& ruta, bool* es_carpeta = nullptr) {
  return rex::filesystem::UwpPathExists(ruta, es_carpeta);
}

bool EsIso(const fs::path& ruta) {
  std::wstring ext = ruta.extension().wstring();
  for (wchar_t& c : ext) {
    c = wchar_t(std::towlower(c));
  }
  return ext == L".iso";
}

std::string Utf8(const fs::path& ruta) {
  return rex::path_to_utf8(ruta);
}

struct Entrada {
  enum class Tipo { kUnidad, kCarpeta, kIso };
  Tipo tipo = Tipo::kCarpeta;
  std::string nombre;
  fs::path ruta;
  // When it was listed through WinRT (removable devices, picker); empty when it came from the Win32 functions.
  wst::StorageFolder carpeta{nullptr};
  wst::StorageFile fichero{nullptr};
  bool con_juego = false;  // a folder with default.xex inside: an extracted game
};

void Ordenar(std::vector<Entrada>& entradas) {
  std::stable_sort(entradas.begin(), entradas.end(), [](const Entrada& a, const Entrada& b) {
    if (a.tipo != b.tipo) {
      return int(a.tipo) < int(b.tipo);
    }
    return _stricmp(a.nombre.c_str(), b.nombre.c_str()) < 0;
  });
}

// Lists a folder with FindFirstFileExFromAppW. False if the app cannot read it this way.
bool ListarWin32(const fs::path& carpeta, std::vector<Entrada>& salida, DWORD& error) {
  WIN32_FIND_DATAW datos = {};
  HANDLE busqueda = FindFirstFileExFromAppW((carpeta / L"*").c_str(), FindExInfoBasic, &datos,
                                            FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (busqueda == INVALID_HANDLE_VALUE) {
    error = GetLastError();
    // An empty drive answers "file not found": it is readable all the same.
    return error == ERROR_FILE_NOT_FOUND;
  }
  do {
    const std::wstring nombre = datos.cFileName;
    if (nombre == L"." || nombre == L"..") {
      continue;
    }
    if (datos.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
      continue;
    }
    Entrada e;
    e.ruta = carpeta / nombre;
    e.nombre = Utf8(fs::path(nombre));
    if (datos.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      e.tipo = Entrada::Tipo::kCarpeta;
      e.con_juego = Existe(e.ruta / L"default.xex");
    } else if (EsIso(e.ruta)) {
      e.tipo = Entrada::Tipo::kIso;
    } else {
      continue;
    }
    salida.push_back(std::move(e));
  } while (FindNextFileW(busqueda, &datos));
  FindClose(busqueda);
  return true;
}

// Opens the image the way the SDK will map it (rex::filesystem::OpenUwpFile: the broker, then the StorageFile)
// and looks for the GDFX magic at the game partition offsets DiscImageDevice tries.
enum class Imagen { kXbox360, kOtra, kNoSeAbre };

Imagen ComprobarImagen(const fs::path& ruta, uint64_t& tamano) {
  HANDLE fichero = HANDLE(rex::filesystem::OpenUwpFile(ruta, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING));
  if (fichero == INVALID_HANDLE_VALUE) {
    return Imagen::kNoSeAbre;
  }
  LARGE_INTEGER bytes = {};
  GetFileSizeEx(fichero, &bytes);
  tamano = uint64_t(bytes.QuadPart);
  static const uint64_t kParticiones[] = {0x00000000, 0x0000FB20, 0x00020600, 0x02080000, 0x0FD90000, 0x18300000};
  Imagen resultado = Imagen::kOtra;
  for (uint64_t particion : kParticiones) {
    const uint64_t posicion = particion + 32 * 2048;
    if (posicion + 20 > tamano) {
      continue;
    }
    OVERLAPPED donde = {};
    donde.Offset = DWORD(posicion);
    donde.OffsetHigh = DWORD(posicion >> 32);
    char magia[20];
    DWORD leidos = 0;
    if (ReadFile(fichero, magia, sizeof(magia), &leidos, &donde) && leidos == sizeof(magia) &&
        std::memcmp(magia, "MICROSOFT*XBOX*MEDIA", sizeof(magia)) == 0) {
      resultado = Imagen::kXbox360;
      break;
    }
  }
  CloseHandle(fichero);
  return resultado;
}

std::string TamanoLegible(uint64_t bytes) {
  return tx::Decimal(double(bytes) / (1024.0 * 1024.0 * 1024.0), 2) + " " + Texto(Id::kGB);
}

// ----------------------------------------------------------------------------------------------------------
//  Graphics settings offered in the launcher (the rest are under "Todos los ajustes", the F4 menu)
// ----------------------------------------------------------------------------------------------------------

struct Opcion {
  Opcion(const char* v, Id t) : valor(v), texto(t) {}
  Opcion(const char* v, const char* l) : valor(v), literal(l) {}
  const char* Mostrar() const { return literal ? literal : Texto(texto); }

  const char* valor;
  Id texto = Id::kCuantos;        // in the launcher's language...
  const char* literal = nullptr;  // ...or the same in all of them ("1920x1080", "2x")
};

struct AjusteLanzador {
  const char* cvar;
  Id etiqueta;
  Id ayuda;  // kCuantos: none
  // Empty: the cvar's own allowed values, shown as they are.
  std::vector<Opcion> opciones;
  bool init_only = false;  // read when the game starts: can be set here, not in the F4 menu
};

const std::vector<AjusteLanzador>& Ajustes() {
  static const std::vector<AjusteLanzador> ajustes = {
      {"nfsmw_resolucion_interna", Id::kAjResolucion, Id::kAjResolucionAyuda,
       {{"automatico", Id::kOpAutomatica},
        {"1920x1080", "1920x1080"},
        {"1280x720", "1280x720 (Xbox 360)"},
        {"1024x576", Id::kOpMasRapida}}},
      {"present_effect", Id::kAjEscalado, Id::kAjEscaladoAyuda,
       {{"bilinear", Id::kOpBilineal}, {"fsr", "AMD FSR 1.0"}, {"cas", Id::kOpSoloNitidez}}},
      {"present_fsr_sharpness_reduction", Id::kAjNitidez, Id::kAjNitidezAyuda,
       {{"0.000000", Id::kOpMaxima},
        {"0.200000", Id::kOpAltaDefecto},
        {"0.500000", Id::kOpMedia},
        {"1.000000", Id::kOpBaja}}},
      {"nfsmw_limite_fps", Id::kAjLimiteFps, Id::kAjLimiteFpsAyuda,
       {{"30", "30"}, {"60", "60"}, {"90", "90"}, {"120", "120"}, {"sin_limite", Id::kOpSinLimite}}},
      {"nfsmw_antialiasing", Id::kAjAntialiasing, Id::kAjAntialiasingAyuda,
       {{"apagado", Id::kOpApagado}, {"fxaa", "FXAA"}}},
      {"nfsmw_resplandor_cielo", Id::kAjResplandor, Id::kCuantos,
       {{"original", Id::kOpOriginal}, {"natural", Id::kOpNatural}, {"suave", Id::kOpSuave}}},
      {"nfsmw_tratamiento_visual", Id::kAjFiltroColor, Id::kCuantos,
       {{"original", Id::kOpOriginal}, {"suave", Id::kOpSuave}, {"apagado", Id::kOpApagado}}},
      {"nfsmw_posproceso", Id::kAjPosproceso, Id::kAjPosprocesoAyuda,
       {{"apagado", Id::kOpApagado},
        {"cine", Id::kOpCine},
        {"sepia", Id::kOpSepia},
        {"noir", Id::kOpNoir},
        {"frio", Id::kOpFrio},
        {"calido", Id::kOpCalido},
        {"vivo", Id::kOpVivo},
        {"matrix", "Matrix"},
        {"crt", "CRT"},
        {"personalizado", Id::kOpPersonalizado}}},
      {"nfsmw_nativo_sombras_escala", Id::kAjSombras, Id::kAjSombrasAyuda,
       {{"64", Id::kOpRapida}, {"100", "100 % (Xbox 360)"}, {"150", "150 %"}, {"200", "200 %"}}},
      // One Xbox One race (AI driving, 2026-12-13): 49.1 / 50.9 fps every frame, 54.9 / 54.9 every 2 frames.
      {"nfsmw_sombras_cada", Id::kAjSombrasRefresco, Id::kAjSombrasRefrescoAyuda,
       {{"1", Id::kOpCadaFotograma}, {"2", Id::kOpCadaDosFotogramas}}},
      {"nfsmw_nativo_anisotropico", Id::kAjAnisotropico, Id::kAjAnisotropicoAyuda,
       {{"0", Id::kOpDesactivado}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}},
       true},
      {"nfsmw_proporcion_pantalla", Id::kAjProporcion, Id::kAjProporcionAyuda,
       {{"0.000000", "16:9 (Xbox 360)"}, {"2.370000", Id::kOpPrototipo}}},
      {"nfsmw_marcador_fps", Id::kAjMarcadorFps, Id::kAjMarcadorFpsAyuda,
       {{"false", Id::kOpNo}, {"true", Id::kOpSi}}},
      {"nfsmw_marcador_cpu_gpu", Id::kAjCpuGpu, Id::kAjCpuGpuAyuda, {{"true", Id::kOpSi}, {"false", Id::kOpNo}}},
  };
  return ajustes;
}

const rex::cvar::FlagEntry* BuscarCvar(const char* nombre) {
  for (const auto& e : rex::cvar::GetRegistry()) {
    if (e.name == nombre) {
      return &e;
    }
  }
  return nullptr;
}

bool MismoValor(const rex::cvar::FlagEntry& entrada, const std::string& actual, const char* valor) {
  if (entrada.type == rex::cvar::FlagType::Double) {
    return std::abs(std::atof(actual.c_str()) - std::atof(valor)) < 1e-3;
  }
  if (entrada.type == rex::cvar::FlagType::Int32 || entrada.type == rex::cvar::FlagType::Uint32 ||
      entrada.type == rex::cvar::FlagType::Int64 || entrada.type == rex::cvar::FlagType::Uint64) {
    return std::atoll(actual.c_str()) == std::atoll(valor);
  }
  return actual == valor;
}

bool PonerCvar(const char* nombre, const std::string& valor, bool init_only) {
  if (init_only) {
    // Init-only cvars are locked once the configuration is loaded, but the game has not started yet: what the
    // launcher sets here is what it reads. The SDK only offers the override under "testing".
    rex::cvar::testing::ScopedLifecycleOverride permiso;
    return rex::cvar::SetFlagByName(nombre, valor);
  }
  return rex::cvar::SetFlagByName(nombre, valor);
}

// ----------------------------------------------------------------------------------------------------------
//  The dialog
// ----------------------------------------------------------------------------------------------------------

// What the asynchronous WinRT operations write back. The dialog may be gone by the time they finish: they keep
// a weak_ptr and post to the UI thread.
struct Estado {
  // Browser
  bool en_raiz = true;
  fs::path carpeta;
  wst::StorageFolder carpeta_storage{nullptr};
  std::vector<Entrada> entradas;
  std::vector<Entrada> unidades_extraibles;  // KnownFolders::RemovableDevices
  bool listando = false;
  uint32_t generacion = 0;
  std::string aviso;
  // Choice
  fs::path juego;
  wst::StorageFile juego_storage{nullptr};
  bool juego_valido = false;
  bool comprobando = false;  // the FutureAccessList entry is being read back
  // What Elegir found out, written when it is drawn (the language can change): kCuantos = nothing yet.
  Id juego_info = Id::kCuantos;
  uint64_t juego_bytes = 0;  // the image's size, for kInfoImagen
  // Saves (nfsmw_partidas_uwp.h)
  enum class ModoPartidas { kNada, kElegirDestino, kElegirUsb, kElegirCopia, kConfirmar };
  ModoPartidas modo_partidas = ModoPartidas::kNada;
  partidas::Resumen resumen;
  bool resumen_listo = false;
  bool listando_partidas = false;
  std::vector<partidas::Unidad> unidades_partidas;
  std::vector<partidas::Copia> copias;
  partidas::Copia copia_elegida;
  bool partidas_ocupado = false;
  std::string partidas_mensaje;
  bool partidas_bien = true;
  partidas::Unidad usb;     // empty ruta: the saves only on the console
  bool preparando = false;  // bringing the saves from the USB drive before the game starts
};

class Lanzador final : public rex::ui::ImGuiDialog {
 public:
  Lanzador(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext& contexto, fs::path datos, fs::path config,
           fs::path sugerido, std::function<void(const fs::path&)> jugar)
      : ImGuiDialog(drawer),
        contexto_(contexto),
        datos_(std::move(datos)),
        config_(std::move(config)),
        jugar_(std::move(jugar)),
        estado_(std::make_shared<Estado>()) {
    rex::filesystem::SetUwpFileOpener(&Abridor);
    version_ = VersionPaquete();
    CargarEleccion(sugerido);
    AbrirRaiz();
  }

  ~Lanzador() override {
    ajustes_.reset();
    fondo_.reset();
    icono_.reset();
  }

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  // ---- choice ----
  fs::path FicheroEleccion() const { return datos_ / "lanzador.txt"; }

  void CargarEleccion(const fs::path& sugerido) {
    std::ifstream f(FicheroEleccion());
    std::string linea;
    std::string juego, token, idioma;
    bool primera = true;
    while (std::getline(f, linea)) {
      if (!linea.empty() && linea.back() == '\r') {
        linea.pop_back();
      }
      // A UTF-8 BOM (Notepad, PowerShell) would hide the first key.
      if (primera && linea.rfind("\xEF\xBB\xBF", 0) == 0) {
        linea.erase(0, 3);
      }
      primera = false;
      const size_t igual = linea.find('=');
      if (igual == std::string::npos) {
        continue;
      }
      const std::string clave = linea.substr(0, igual), valor = linea.substr(igual + 1);
      if (clave == "juego") {
        juego = valor;
      } else if (clave == "token") {
        token = valor;
      } else if (clave == "directo") {
        directo_ = valor == "1";
      } else if (clave == "partidas_usb") {
        estado_->usb.ruta = rex::to_path(valor).wstring();
      } else if (clave == "partidas_usb_nombre") {
        estado_->usb.nombre = valor;
      } else if (clave == "idioma") {
        idioma = valor;
      }
    }
    // CargarFuente has already read it, to make the fonts; this is for when it did not run.
    if (idioma != tx::Elegido()) {
      CambiarIdioma(idioma);
    }
    if (!juego.empty()) {
      Elegir(rex::to_path(juego), nullptr);
      if (!token.empty() && !estado_->juego_valido) {
        RecuperarDeFutureAccessList(rex::to_path(juego));
      }
    } else if (!sugerido.empty()) {
      Elegir(sugerido, nullptr);
    }
    cuenta_atras_desde_ = std::chrono::steady_clock::now();
  }

  void GuardarEleccion() {
    std::ofstream f(FicheroEleccion(), std::ios::trunc);
    f << "juego=" << Utf8(estado_->juego) << "\n";
    f << "token=" << (estado_->juego_storage ? "juego" : "") << "\n";
    f << "directo=" << (directo_ ? 1 : 0) << "\n";
    f << "partidas_usb=" << Utf8(fs::path(estado_->usb.ruta)) << "\n";
    f << "partidas_usb_nombre=" << estado_->usb.nombre << "\n";
    f << "idioma=" << tx::Elegido() << "\n";  // empty: the console's
  }

  // The language chosen in the header ("" = the console's). The fonts are made again before the next frame when
  // the texts need other glyphs.
  void CambiarIdioma(const std::string& codigo) {
    const tx::Idioma antes = tx::Actual();
    tx::Elegir(codigo);
    if (tx::Actual() != antes && imgui_drawer()) {
      imgui_drawer()->RequestFontRebuild();
    }
    REXLOG_INFO("[lanzador] idioma: {} ({})", codigo.empty() ? "el de la consola" : codigo,
                tx::Codigo(tx::Actual()));
  }

  std::string InfoJuego(tx::Idioma idioma) const {
    const auto& e = *estado_;
    if (e.juego_info == Id::kCuantos) {
      return {};
    }
    return tx::Formato(idioma, e.juego_info, {TamanoLegible(e.juego_bytes)});
  }

  // The root entries made by AbrirRaiz are named in the current language when they are drawn.
  std::string NombreVisible(const Entrada& en) const {
    if (en.tipo == Entrada::Tipo::kUnidad && !en.carpeta) {
      if (Clave(en.ruta) == Clave(datos_)) {
        return Texto(Id::kCarpetaApp);
      }
      const std::wstring raiz = en.ruta.wstring();
      if (raiz.size() == 3 && raiz[1] == L':') {
        return tx::Formato(Id::kUnidadLetra, {std::string(1, char(raiz[0])) + ":"});
      }
    }
    return en.nombre;
  }

  void RecuperarDeFutureAccessList(const fs::path& ruta) {
    try {
      auto lista = wst::AccessCache::StorageApplicationPermissions::FutureAccessList();
      if (!lista.ContainsItem(kTokenJuego)) {
        return;
      }
      estado_->comprobando = true;
      std::weak_ptr<Estado> debil = estado_;
      auto& contexto = contexto_;
      auto* yo = this;
      lista.GetFileAsync(kTokenJuego).Completed(
          [debil, &contexto, yo, ruta](const wf::IAsyncOperation<wst::StorageFile>& op, wf::AsyncStatus estado) {
            wst::StorageFile fichero{nullptr};
            if (estado == wf::AsyncStatus::Completed) {
              try {
                fichero = op.GetResults();
              } catch (const winrt::hresult_error&) {
              }
            }
            contexto.CallInUIThreadDeferred([debil, yo, fichero, ruta]() {
              auto e = debil.lock();
              if (!e) {
                return;
              }
              e->comprobando = false;
              if (fichero && Clave(fs::path(std::wstring(fichero.Path()))) == Clave(ruta)) {
                yo->Elegir(ruta, fichero);
              }
            });
          });
    } catch (const winrt::hresult_error& e) {
      estado_->comprobando = false;
      REXLOG_WARN("[lanzador] FutureAccessList: {:08X}", uint32_t(e.code()));
    }
  }

  void Elegir(const fs::path& ruta, const wst::StorageFile& fichero) {
    auto& e = *estado_;
    e.juego = ruta;
    e.juego_storage = fichero;
    e.juego_info = Id::kCuantos;
    e.juego_bytes = 0;
    if (fichero) {
      RegistrarFichero(fichero);
    }
    bool es_carpeta = false;
    if (!Existe(ruta, &es_carpeta)) {
      e.juego_valido = false;
      e.juego_info = Id::kInfoNoSeEncuentra;
      return;
    }
    if (es_carpeta) {
      e.juego_valido = Existe(ruta / L"default.xex");
      e.juego_info = e.juego_valido ? Id::kInfoCarpetaJuego : Id::kInfoSinXex;
      return;
    }
    uint64_t tamano = 0;
    switch (ComprobarImagen(ruta, tamano)) {
      case Imagen::kXbox360:
        e.juego_valido = true;
        e.juego_info = Id::kInfoImagen;
        e.juego_bytes = tamano;
        break;
      case Imagen::kOtra:
        e.juego_valido = false;
        e.juego_info = Id::kInfoNoEsImagen;
        break;
      case Imagen::kNoSeAbre:
        e.juego_valido = false;
        e.juego_info = Id::kInfoNoSeAbre;
        break;
    }
  }

  // With the saves on a USB drive, the drive's are brought first if they are newer; then JugarYa.
  void Jugar() {
    auto& e = *estado_;
    if (!e.juego_valido || e.preparando || arrancar_) {
      return;
    }
    cuenta_atras_cancelada_ = true;
    if (!e.usb.ruta.empty()) {
      e.preparando = true;
      e.partidas_mensaje = Texto(Id::kComprobandoUsb);
      partidas::TraerDelUsb(datos_, e.usb,
                            AlTerminar<partidas::Resultado>([](Estado& e, Lanzador& yo, partidas::Resultado r) {
                              e.preparando = false;
                              e.partidas_mensaje = r.mensaje;
                              e.partidas_bien = r.bien;
                              yo.JugarYa();
                            }));
      return;
    }
    JugarYa();
  }

  void JugarYa() {
    auto& e = *estado_;
    if (e.juego_storage) {
      try {
        wst::AccessCache::StorageApplicationPermissions::FutureAccessList().AddOrReplace(kTokenJuego,
                                                                                        e.juego_storage);
      } catch (const winrt::hresult_error& err) {
        REXLOG_WARN("[lanzador] no se pudo guardar el permiso del juego: {:08X}", uint32_t(err.code()));
      }
    }
    GuardarEleccion();
    rex::cvar::SaveConfig(config_);
    REXLOG_INFO("[lanzador] juego: {} ({})", Utf8(e.juego), InfoJuego(tx::Idioma::kEs));
    if (!e.usb.ruta.empty()) {
      partidas::ActivarCopiaAutomatica(datos_, e.usb);
    }
    // The dialog closes on the next frame, drawing nothing: ImGuiDialog::Draw deletes it right after OnDraw, before
    // the frame is rendered, and a frame that still drew the background would render a freed texture.
    arrancar_ = true;
  }

  // ---- saves ----
  // Wraps what to do with an asynchronous result: on the UI thread, and only if the dialog still exists.
  template <typename T>
  std::function<void(T)> AlTerminar(std::function<void(Estado&, Lanzador&, T)> hacer) {
    std::weak_ptr<Estado> debil = estado_;
    auto& contexto = contexto_;
    auto* yo = this;
    return [debil, &contexto, yo, hacer](T resultado) {
      contexto.CallInUIThreadDeferred([debil, yo, hacer, resultado]() {
        auto e = debil.lock();
        if (!e) {
          return;
        }
        hacer(*e, *yo, resultado);
      });
    };
  }

  void Terminado(Estado& e, const partidas::Resultado& r, const std::string& antes = {}) {
    e.partidas_ocupado = false;
    e.partidas_mensaje = antes.empty() ? r.mensaje : antes + "\n" + r.mensaje;
    e.partidas_bien = r.bien;
    e.resumen_listo = false;
  }

  // A list of drives or copies has just appeared or changed: the gamepad's focus goes to it, and it is scrolled
  // into view for a few frames (its panel takes its new height one frame late).
  void PedirFoco() {
    enfocar_lista_ = true;
    desplazar_lista_ = 3;
  }

  void PedirUnidades(Estado::ModoPartidas modo) {
    auto& e = *estado_;
    e.modo_partidas = modo;
    e.listando_partidas = true;
    e.unidades_partidas.clear();
    PedirFoco();
    partidas::ListarUnidades(AlTerminar<std::vector<partidas::Unidad>>(
        [](Estado& e, Lanzador& yo, std::vector<partidas::Unidad> unidades) {
          e.unidades_partidas = std::move(unidades);
          e.listando_partidas = false;
          yo.PedirFoco();
        }));
  }

  void PedirCopias() {
    auto& e = *estado_;
    e.modo_partidas = Estado::ModoPartidas::kElegirCopia;
    e.listando_partidas = true;
    e.copias.clear();
    PedirFoco();
    partidas::ListarCopias(datos_, AlTerminar<std::vector<partidas::Copia>>(
                                       [](Estado& e, Lanzador& yo, std::vector<partidas::Copia> copias) {
                                         e.copias = std::move(copias);
                                         e.listando_partidas = false;
                                         yo.PedirFoco();
                                       }));
  }

  void CopiarA(const partidas::Unidad& unidad) {
    auto& e = *estado_;
    e.modo_partidas = Estado::ModoPartidas::kNada;
    e.partidas_ocupado = true;
    e.partidas_mensaje = Texto(Id::kCopiando);
    partidas::CopiarA(datos_, unidad, AlTerminar<partidas::Resultado>([](Estado& e, Lanzador& yo, partidas::Resultado r) {
                        yo.Terminado(e, r);
                      }));
  }

  void RestaurarElegida() {
    auto& e = *estado_;
    e.modo_partidas = Estado::ModoPartidas::kNada;
    e.partidas_ocupado = true;
    e.partidas_mensaje = Texto(Id::kRestaurando);
    partidas::Restaurar(datos_, e.copia_elegida,
                        AlTerminar<partidas::Resultado>([](Estado& e, Lanzador& yo, partidas::Resultado r) {
                          yo.Terminado(e, r);
                          // With the saves on the USB drive, what was restored goes there too.
                          if (r.bien && !e.usb.ruta.empty()) {
                            yo.EscribirEnUsb(r.mensaje);
                          }
                        }));
  }

  // The saves on this USB drive from now on: first the drive's, if they are newer; then the console's go to it.
  void UsarUsb(const partidas::Unidad& unidad) {
    auto& e = *estado_;
    e.usb = unidad;
    e.modo_partidas = Estado::ModoPartidas::kNada;
    GuardarEleccion();
    e.partidas_ocupado = true;
    e.partidas_mensaje = Texto(Id::kComprobandoUsb);
    partidas::TraerDelUsb(datos_, unidad,
                          AlTerminar<partidas::Resultado>([](Estado& e, Lanzador& yo, partidas::Resultado r) {
                            yo.Terminado(e, r);
                            if (r.bien) {
                              yo.EscribirEnUsb(r.mensaje);
                            }
                          }));
  }

  void EscribirEnUsb(const std::string& antes) {
    auto& e = *estado_;
    e.partidas_ocupado = true;
    partidas::EscribirEnUsb(datos_, e.usb,
                            AlTerminar<partidas::Resultado>([antes](Estado& e, Lanzador& yo, partidas::Resultado r) {
                              yo.Terminado(e, r, antes);
                            }));
  }

  void SoloConsola() {
    auto& e = *estado_;
    e.usb = {};
    e.modo_partidas = Estado::ModoPartidas::kNada;
    GuardarEleccion();
    e.partidas_mensaje = Texto(Id::kSoloConsolaHecho);
    e.partidas_bien = true;
  }

  // ---- browser ----
  void AbrirRaiz() {
    auto& e = *estado_;
    ++e.generacion;
    e.en_raiz = true;
    e.carpeta.clear();
    e.carpeta_storage = nullptr;
    e.aviso.clear();
    e.listando = false;
    e.entradas.clear();
    {
      Entrada local;
      local.tipo = Entrada::Tipo::kUnidad;
      local.nombre = "LocalState";  // shown as kCarpetaApp (NombreVisible)
      local.ruta = datos_;
      e.entradas.push_back(local);
    }
    // Drive letters, through the broker (PC with file system access).
    const DWORD unidades = GetLogicalDrives();
    for (int i = 2; i < 26; ++i) {  // from C:
      if (unidades & (1u << i)) {
        Entrada u;
        u.tipo = Entrada::Tipo::kUnidad;
        const wchar_t raiz[] = {wchar_t(L'A' + i), L':', L'\\', 0};
        u.ruta = fs::path(raiz);
        u.nombre = std::string(1, char('A' + i)) + ":";  // shown as kUnidadLetra (NombreVisible)
        e.entradas.push_back(u);
      }
    }
    // Removable drives as StorageFolders: on Xbox the only way into a USB drive.
    try {
      std::weak_ptr<Estado> debil = estado_;
      auto& contexto = contexto_;
      const uint32_t generacion = e.generacion;
      wst::KnownFolders::RemovableDevices().GetFoldersAsync().Completed(
          [debil, &contexto, generacion](
              const wf::IAsyncOperation<wf::Collections::IVectorView<wst::StorageFolder>>& op,
              wf::AsyncStatus estado) {
            std::vector<Entrada> extraibles;
            if (estado == wf::AsyncStatus::Completed) {
              try {
                for (const auto& carpeta : op.GetResults()) {
                  Entrada u;
                  u.tipo = Entrada::Tipo::kUnidad;
                  u.ruta = fs::path(std::wstring(carpeta.Path()));
                  u.nombre = winrt::to_string(carpeta.DisplayName());
                  u.carpeta = carpeta;
                  extraibles.push_back(std::move(u));
                }
              } catch (const winrt::hresult_error&) {
              }
            }
            contexto.CallInUIThreadDeferred([debil, generacion, extraibles = std::move(extraibles)]() {
              auto e = debil.lock();
              if (!e) {
                return;
              }
              e->unidades_extraibles = extraibles;
              if (!e->en_raiz || e->generacion != generacion) {
                return;
              }
              // The same drive through WinRT replaces the plain letter: it gets in where the broker does not.
              for (const auto& u : extraibles) {
                bool sustituida = false;
                for (auto& actual : e->entradas) {
                  if (!actual.carpeta && Clave(actual.ruta) == Clave(u.ruta)) {
                    actual = u;
                    sustituida = true;
                    break;
                  }
                }
                if (!sustituida) {
                  e->entradas.push_back(u);
                }
              }
            });
          });
    } catch (const winrt::hresult_error& err) {
      REXLOG_WARN("[lanzador] dispositivos extraibles no disponibles: {:08X}", uint32_t(err.code()));
    }
  }

  void Entrar(const fs::path& ruta, const wst::StorageFolder& carpeta) {
    auto& e = *estado_;
    ++e.generacion;
    e.en_raiz = false;
    e.carpeta = ruta;
    e.carpeta_storage = carpeta;
    e.aviso.clear();
    e.entradas.clear();
    std::vector<Entrada> entradas;
    DWORD error = 0;
    if (ListarWin32(ruta, entradas, error)) {
      Ordenar(entradas);
      e.entradas = std::move(entradas);
      e.listando = false;
      return;
    }
    // Not through the broker: the StorageFolder, if this folder came as one; otherwise ask WinRT for it.
    e.listando = true;
    std::weak_ptr<Estado> debil = estado_;
    auto& contexto = contexto_;
    const uint32_t generacion = e.generacion;
    auto listar = [debil, &contexto, generacion](const wst::StorageFolder& carpeta) {
      carpeta.GetItemsAsync().Completed(
          [debil, &contexto, generacion](
              const wf::IAsyncOperation<wf::Collections::IVectorView<wst::IStorageItem>>& op,
              wf::AsyncStatus estado) {
            std::vector<Entrada> entradas;
            std::string aviso;
            if (estado == wf::AsyncStatus::Completed) {
              try {
                for (const auto& item : op.GetResults()) {
                  Entrada en;
                  en.nombre = winrt::to_string(item.Name());
                  en.ruta = fs::path(std::wstring(item.Path()));
                  if (item.IsOfType(wst::StorageItemTypes::Folder)) {
                    en.tipo = Entrada::Tipo::kCarpeta;
                    en.carpeta = item.as<wst::StorageFolder>();
                  } else if (EsIso(en.ruta)) {
                    en.tipo = Entrada::Tipo::kIso;
                    en.fichero = item.as<wst::StorageFile>();
                  } else {
                    continue;
                  }
                  entradas.push_back(std::move(en));
                }
              } catch (const winrt::hresult_error& err) {
                aviso = std::string(Texto(Id::kNoSeLeeCarpeta)) + " (" + winrt::to_string(err.message()) + ")";
              }
            } else {
              aviso = Texto(Id::kNoSeLeeCarpeta);
            }
            Ordenar(entradas);
            contexto.CallInUIThreadDeferred(
                [debil, generacion, entradas = std::move(entradas), aviso = std::move(aviso)]() {
                  auto e = debil.lock();
                  if (!e || e->generacion != generacion) {
                    return;
                  }
                  e->listando = false;
                  e->entradas = entradas;
                  e->aviso = aviso;
                });
          });
    };
    try {
      if (carpeta) {
        listar(carpeta);
        return;
      }
      wst::StorageFolder::GetFolderFromPathAsync(ruta.wstring())
          .Completed([debil, &contexto, generacion, listar, error](
                         const wf::IAsyncOperation<wst::StorageFolder>& op, wf::AsyncStatus estado) {
            wst::StorageFolder carpeta{nullptr};
            if (estado == wf::AsyncStatus::Completed) {
              try {
                carpeta = op.GetResults();
              } catch (const winrt::hresult_error&) {
              }
            }
            if (carpeta) {
              listar(carpeta);
              return;
            }
            contexto.CallInUIThreadDeferred([debil, generacion, error]() {
              auto e = debil.lock();
              if (!e || e->generacion != generacion) {
                return;
              }
              e->listando = false;
              e->aviso = tx::Formato(Id::kSinPermisoCarpeta, {std::to_string(error)});
            });
          });
    } catch (const winrt::hresult_error& err) {
      e.listando = false;
      e.aviso = std::string(Texto(Id::kNoSeLeeCarpeta)) + " (" + winrt::to_string(err.message()) + ")";
    }
  }

  void Subir() {
    auto& e = *estado_;
    if (e.en_raiz) {
      return;
    }
    const fs::path padre = e.carpeta.parent_path();
    if (padre.empty() || padre == e.carpeta) {
      AbrirRaiz();
      return;
    }
    // Going up from a StorageFolder: WinRT can give the parent, but only within what was granted. The plain path
    // is tried first and the drive's StorageFolder serves as the way back in.
    wst::StorageFolder unidad{nullptr};
    for (const auto& u : e.unidades_extraibles) {
      if (Clave(u.ruta) == Clave(padre) || Clave(u.ruta) == Clave(padre / "")) {
        unidad = u.carpeta;
      }
    }
    if (e.carpeta_storage && !unidad) {
      std::weak_ptr<Estado> debil = estado_;
      auto& contexto = contexto_;
      auto* yo = this;
      const uint32_t generacion = e.generacion;
      try {
        e.carpeta_storage.GetParentAsync().Completed(
            [debil, &contexto, yo, generacion, padre](const wf::IAsyncOperation<wst::StorageFolder>& op,
                                                     wf::AsyncStatus estado) {
              wst::StorageFolder carpeta{nullptr};
              if (estado == wf::AsyncStatus::Completed) {
                try {
                  carpeta = op.GetResults();
                } catch (const winrt::hresult_error&) {
                }
              }
              contexto.CallInUIThreadDeferred([debil, yo, generacion, padre, carpeta]() {
                auto e = debil.lock();
                if (!e || e->generacion != generacion) {
                  return;
                }
                yo->Entrar(padre, carpeta);
              });
            });
        e.listando = true;
        return;
      } catch (const winrt::hresult_error&) {
      }
    }
    Entrar(padre, unidad);
  }

  void Examinar() {
    try {
      wst::Pickers::FileOpenPicker selector;
      selector.ViewMode(wst::Pickers::PickerViewMode::List);
      selector.SuggestedStartLocation(wst::Pickers::PickerLocationId::ComputerFolder);
      selector.FileTypeFilter().Append(L".iso");
      std::weak_ptr<Estado> debil = estado_;
      auto& contexto = contexto_;
      auto* yo = this;
      selector.PickSingleFileAsync().Completed(
          [debil, &contexto, yo](const wf::IAsyncOperation<wst::StorageFile>& op, wf::AsyncStatus estado) {
            wst::StorageFile fichero{nullptr};
            if (estado == wf::AsyncStatus::Completed) {
              try {
                fichero = op.GetResults();
              } catch (const winrt::hresult_error&) {
              }
            }
            if (!fichero) {
              return;  // cancelled
            }
            contexto.CallInUIThreadDeferred([debil, yo, fichero]() {
              if (!debil.lock()) {
                return;
              }
              yo->Elegir(fs::path(std::wstring(fichero.Path())), fichero);
            });
          });
    } catch (const winrt::hresult_error& err) {
      estado_->aviso = tx::Formato(Id::kSelectorNoDisponible, {winrt::to_string(err.message())});
    }
  }

  void Activar(const Entrada& en) {
    switch (en.tipo) {
      case Entrada::Tipo::kUnidad:
      case Entrada::Tipo::kCarpeta:
        Entrar(en.ruta, en.carpeta);
        break;
      case Entrada::Tipo::kIso:
        Elegir(en.ruta, en.fichero);
        break;
    }
  }

  // ---- drawing ----
  void DibujarExplorador(float escala);
  void DibujarAjustes(float escala);
  void DibujarPartidas(float escala);
  void DibujarListaPartidas(float escala);
  void DibujarFondo(const ImGuiViewport* vista);
  void CargarTexturas();

  rex::ui::WindowedAppContext& contexto_;
  fs::path datos_;
  fs::path config_;
  std::function<void(const fs::path&)> jugar_;
  std::shared_ptr<Estado> estado_;
  std::unique_ptr<rex::ui::SettingsDialog> ajustes_;
  bool directo_ = false;
  bool cuenta_atras_cancelada_ = false;
  std::chrono::steady_clock::time_point cuenta_atras_desde_{};
  int pestana_ = 0;           // 0 juego, 1 graficos, 2 partidas
  int pestana_forzada_ = -1;  // LB/RB
  bool primer_fotograma_ = true;
  bool arrancar_ = false;      // JugarYa: close on the next frame and start the game
  bool enfocar_lista_ = false;  // a list of drives or copies has just appeared: the gamepad goes to it
  int desplazar_lista_ = 0;      // frames left to scroll that list into view
  // Chosen in the header during the frame, applied at its end: the frame is drawn whole with the fonts and texts
  // it began with.
  std::optional<std::string> idioma_pedido_;
  std::string version_;
  // From Assets\ (tools/recursos_uwp.py): the title screen behind the launcher, and the icon in the header.
  std::unique_ptr<rex::ui::ImmediateTexture> fondo_;
  std::unique_ptr<rex::ui::ImmediateTexture> icono_;
  bool texturas_cargadas_ = false;
};

void Lanzador::DibujarExplorador(float escala) {
  auto& e = *estado_;
  if (ImGui::Button(e.en_raiz ? Texto(Id::kUnidades) : Texto(Id::kSubir))) {
    Subir();
  }
  ImGui::SameLine();
  ImGui::TextUnformatted(e.en_raiz ? Texto(Id::kEligeUnidad) : Utf8(e.carpeta).c_str());
  if (!e.en_raiz) {
    const bool con_juego = !e.carpeta_storage && Existe(e.carpeta / L"default.xex");
    if (con_juego) {
      ImGui::SameLine();
      if (ImGui::Button(Texto(Id::kUsarCarpeta))) {
        Elegir(e.carpeta, nullptr);
      }
    }
  }
  if (!e.aviso.empty()) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", e.aviso.c_str());
    ImGui::PopTextWrapPos();
  }
  ImGui::BeginChild("##lista", ImVec2(0, -1.0f), ImGuiChildFlags_Borders);
  if (e.listando) {
    ImGui::TextDisabled("%s", Texto(Id::kLeyendo));
  } else if (e.entradas.empty()) {
    ImGui::TextDisabled("%s", Texto(Id::kCarpetaVacia));
  }
  // Copy: activating an entry replaces the list.
  const std::vector<Entrada> entradas = e.entradas;
  for (size_t i = 0; i < entradas.size(); ++i) {
    const Entrada& en = entradas[i];
    std::string texto;
    switch (en.tipo) {
      case Entrada::Tipo::kUnidad:
        texto = std::string(Texto(Id::kEtiquetaUnidad)) + "  " + NombreVisible(en);
        break;
      case Entrada::Tipo::kCarpeta:
        texto = std::string(Texto(Id::kEtiquetaCarpeta)) + "  " + en.nombre +
                (en.con_juego ? std::string("   ") + Texto(Id::kJuegoExtraido) : std::string());
        break;
      case Entrada::Tipo::kIso:
        texto = "[iso]  " + en.nombre;
        break;
    }
    const bool elegida = en.tipo == Entrada::Tipo::kIso && Clave(en.ruta) == Clave(e.juego);
    ImGui::PushID(int(i));
    if (ImGui::Selectable(texto.c_str(), elegida, ImGuiSelectableFlags_AllowDoubleClick,
                          ImVec2(0, ImGui::GetTextLineHeight() * 1.4f))) {
      Activar(en);
    }
    ImGui::PopID();
  }
  (void)escala;
  ImGui::EndChild();
}

void Lanzador::DibujarAjustes(float escala) {
  // The combos start after the longest label (in German or Polish they are longer than in Spanish).
  float ancho_etiquetas = 0.0f;
  for (const AjusteLanzador& a : Ajustes()) {
    ancho_etiquetas = std::max(ancho_etiquetas, ImGui::CalcTextSize(Texto(a.etiqueta)).x);
  }
  const float columna = std::max(430.0f * escala, ancho_etiquetas + 32.0f * escala);
  for (const AjusteLanzador& a : Ajustes()) {
    const rex::cvar::FlagEntry* entrada = BuscarCvar(a.cvar);
    if (!entrada) {
      continue;  // not in this build
    }
    const std::string actual = entrada->getter();
    ImGui::PushID(a.cvar);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(Texto(a.etiqueta));
    ImGui::SameLine(columna);
    ImGui::SetNextItemWidth(480.0f * escala);
    std::vector<Opcion> opciones = a.opciones;
    std::vector<std::string> propios;
    if (opciones.empty()) {
      propios = entrada->constraints.allowed_values;
      for (const auto& v : propios) {
        opciones.emplace_back(v.c_str(), v.c_str());
      }
    }
    const char* texto_actual = actual.c_str();
    for (const auto& o : opciones) {
      if (MismoValor(*entrada, actual, o.valor)) {
        texto_actual = o.Mostrar();
      }
    }
    if (ImGui::BeginCombo("##v", texto_actual)) {
      for (const auto& o : opciones) {
        const bool sel = MismoValor(*entrada, actual, o.valor);
        if (ImGui::Selectable(o.Mostrar(), sel)) {
          if (!PonerCvar(a.cvar, o.valor, a.init_only)) {
            REXLOG_WARN("[lanzador] no se pudo poner {} = {}", a.cvar, o.valor);
          }
        }
        if (sel) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }
    if (a.ayuda != Id::kCuantos) {
      ImGui::SetCursorPosX(columna);
      Nota(escala, Texto(a.ayuda));
    }
    ImGui::Dummy(ImVec2(0.0f, 4.0f * escala));
    ImGui::PopID();
  }
  ImGui::Spacing();
  ImGui::Separator();
  ImGui::Spacing();
  if (ImGui::Button(ajustes_ ? Texto(Id::kCerrarAjustes) : Texto(Id::kTodosAjustes))) {
    if (ajustes_) {
      ajustes_.reset();
    } else {
      ajustes_ = std::make_unique<rex::ui::SettingsDialog>(imgui_drawer(), config_);
    }
  }
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  Nota(escala, Texto(Id::kMenuCompleto));
}

void Lanzador::DibujarListaPartidas(float escala) {
  auto& e = *estado_;
  using Modo = Estado::ModoPartidas;
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.35f));
  ImGui::BeginChild("##elegir", ImVec2(0, 0),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
  const float alto_fila = ImGui::GetTextLineHeight() * 1.5f;
  bool cancelar = false;
  if (e.modo_partidas == Modo::kConfirmar) {
    const auto& c = e.copia_elegida;
    ImGui::TextUnformatted(Texto(Id::kRestaurarPregunta));
    ImGui::TextColored(kAcento, "%s", c.nombre.c_str());
    Nota(escala, tx::Formato(Id::kDetalleConfirmar,
                             {partidas::Donde(c), partidas::Tamano(c.bytes), partidas::Fecha(c.fecha)}));
    if (BotonAcento(Texto(Id::kSiRestaurar))) {
      RestaurarElegida();
    }
    if (enfocar_lista_) {
      ImGui::SetKeyboardFocusHere(-1);
      enfocar_lista_ = false;
    }
    ImGui::SameLine();
    cancelar = ImGui::Button(Texto(Id::kCancelar));
  } else {
    const bool elegir_copia = e.modo_partidas == Modo::kElegirCopia;
    ImGui::TextUnformatted(elegir_copia                               ? Texto(Id::kEligeCopia)
                           : e.modo_partidas == Modo::kElegirUsb ? Texto(Id::kEligeUsb)
                                                                     : Texto(Id::kEligeDestino));
    if (e.listando_partidas) {
      ImGui::TextDisabled("%s", elegir_copia ? Texto(Id::kBuscandoCopias) : Texto(Id::kBuscandoUsb));
    } else if (elegir_copia) {
      if (e.copias.empty()) {
        ImGui::TextDisabled("%s", Texto(Id::kSinCopias));
      }
      const std::vector<partidas::Copia> copias = e.copias;
      for (size_t i = 0; i < copias.size(); ++i) {
        const auto& c = copias[i];
        char texto[512];
        std::snprintf(texto, sizeof(texto), "%s   (%s, %s, %s)", c.nombre.c_str(), partidas::Donde(c).c_str(),
                      partidas::Tamano(c.bytes).c_str(), partidas::Fecha(c.fecha).c_str());
        ImGui::PushID(int(i));
        if (ImGui::Selectable(texto, false, ImGuiSelectableFlags_None, ImVec2(0, alto_fila))) {
          e.copia_elegida = c;
          e.modo_partidas = Modo::kConfirmar;
          PedirFoco();
        }
        if (enfocar_lista_ && i == 0) {
          ImGui::SetKeyboardFocusHere(-1);
          enfocar_lista_ = false;
        }
        ImGui::PopID();
      }
    } else {
      if (e.unidades_partidas.empty()) {
        ImGui::TextDisabled("%s", Texto(Id::kSinUsb));
      }
      const std::vector<partidas::Unidad> unidades = e.unidades_partidas;
      for (size_t i = 0; i < unidades.size(); ++i) {
        const auto& u = unidades[i];
        const std::string texto = u.nombre + "   (" + Utf8(fs::path(u.ruta)) + ")";
        ImGui::PushID(int(i));
        if (ImGui::Selectable(texto.c_str(), false, ImGuiSelectableFlags_None, ImVec2(0, alto_fila))) {
          if (e.modo_partidas == Modo::kElegirUsb) {
            UsarUsb(u);
          } else {
            CopiarA(u);
          }
        }
        if (enfocar_lista_ && i == 0) {
          ImGui::SetKeyboardFocusHere(-1);
          enfocar_lista_ = false;
        }
        ImGui::PopID();
      }
    }
    cancelar = ImGui::Button(Texto(Id::kCancelar));
    if (enfocar_lista_ && !e.listando_partidas) {
      ImGui::SetKeyboardFocusHere(-1);  // nothing to choose: the focus goes to Cancelar
      enfocar_lista_ = false;
    }
  }
  if (cancelar) {
    e.modo_partidas = Modo::kNada;
  }
  ImGui::EndChild();
  ImGui::PopStyleColor();
  if (desplazar_lista_ > 0) {
    ImGui::SetScrollHereY(1.0f);  // the list's bottom into view
    --desplazar_lista_;
  }
}

void Lanzador::DibujarPartidas(float escala) {
  auto& e = *estado_;
  using Modo = Estado::ModoPartidas;
  if (!e.resumen_listo && !e.partidas_ocupado && !e.preparando) {
    e.resumen = partidas::Resumir(datos_);
    e.resumen_listo = true;
  }
  const bool ocupado = e.partidas_ocupado || e.preparando;
  const bool en_usb = !e.usb.ruta.empty();

  Seccion(Texto(Id::kSecPartidas));
  if (e.resumen.ficheros == 0) {
    ImGui::TextDisabled("%s", Texto(Id::kSinPartidas));
  } else {
    ImGui::TextUnformatted(tx::Formato(Id::kResumenPartidas,
                                       {tx::Partidas(e.resumen.partidas), partidas::Tamano(e.resumen.bytes),
                                        partidas::Fecha(e.resumen.ultima)})
                               .c_str());
  }
  Nota(escala, tx::Formato(Id::kEstanEn, {Utf8(datos_)}));

  ImGui::Dummy(ImVec2(0.0f, 10.0f * escala));
  Seccion(Texto(Id::kSecDonde));
  ImGui::BeginDisabled(ocupado);
  if (BotonOpcion(Texto(Id::kSoloConsola), !en_usb) && en_usb) {
    SoloConsola();
  }
  ImGui::SameLine();
  const std::string texto_usb =
      en_usb ? tx::Formato(Id::kConsolaYUsbNombre, {e.usb.nombre}) : std::string(Texto(Id::kConsolaYUsb));
  if (BotonOpcion(texto_usb.c_str(), en_usb)) {
    PedirUnidades(Modo::kElegirUsb);
  }
  ImGui::EndDisabled();
  if (en_usb) {
    Nota(escala, tx::Formato(Id::kNotaUsbActivo, {Utf8(fs::path(e.usb.ruta))}));
  } else {
    Nota(escala, Texto(Id::kNotaUsbInactivo));
  }
  if (e.modo_partidas == Modo::kElegirUsb) {
    DibujarListaPartidas(escala);
  }

  ImGui::Dummy(ImVec2(0.0f, 10.0f * escala));
  Seccion(Texto(Id::kSecCopias));
  ImGui::BeginDisabled(ocupado);
  if (ImGui::Button(Texto(Id::kCopiarUsb))) {
    PedirUnidades(Modo::kElegirDestino);
  }
  ImGui::SameLine();
  if (ImGui::Button(Texto(Id::kCopiarConsola))) {
    CopiarA({});
  }
  ImGui::SameLine();
  if (ImGui::Button(Texto(Id::kRestaurarCopia))) {
    PedirCopias();
  }
  ImGui::EndDisabled();
  Nota(escala, Texto(Id::kNotaCopias));
  if (e.modo_partidas == Modo::kElegirDestino || e.modo_partidas == Modo::kElegirCopia ||
      e.modo_partidas == Modo::kConfirmar) {
    DibujarListaPartidas(escala);
  }

  if (ocupado || !e.partidas_mensaje.empty()) {
    ImGui::Dummy(ImVec2(0.0f, 6.0f * escala));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(ocupado ? kAviso : e.partidas_bien ? kBien : kMal, "%s",
                       e.partidas_mensaje.empty() ? Texto(Id::kTrabajando) : e.partidas_mensaje.c_str());
    ImGui::PopTextWrapPos();
  }
}

void Lanzador::CargarTexturas() {
  if (texturas_cargadas_) {
    return;
  }
  texturas_cargadas_ = true;
  rex::ui::ImmediateDrawer* dibujante = imgui_drawer() ? imgui_drawer()->immediate_drawer() : nullptr;
  if (!dibujante) {
    REXLOG_WARN("[lanzador] sin ImmediateDrawer: sin imagen de fondo");
    return;
  }
  const fs::path carpeta = rex::filesystem::GetExecutableFolder() / "Assets";
  auto cargar = [&](const char* nombre) -> std::unique_ptr<rex::ui::ImmediateTexture> {
    std::ifstream f(carpeta / nombre, std::ios::binary);
    const std::vector<uint8_t> datos((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    int ancho = 0, alto = 0;
    const std::vector<uint8_t> rgba = rex::ui::DecodeImageRGBA(datos.data(), datos.size(), ancho, alto);
    if (rgba.empty()) {
      REXLOG_WARN("[lanzador] no se pudo cargar {}", Utf8(carpeta / nombre));
      return nullptr;
    }
    return dibujante->CreateTexture(uint32_t(ancho), uint32_t(alto), rex::ui::ImmediateTextureFilter::kLinear, false,
                                    rgba.data());
  };
  fondo_ = cargar("fondo_lanzador.png");
  icono_ = cargar("Square71x71Logo.png");
}

// The title screen filling the window (cut to its shape), darkened so the text reads over it.
void Lanzador::DibujarFondo(const ImGuiViewport* vista) {
  ImDrawList* lista = ImGui::GetBackgroundDrawList();
  const ImVec2 p0 = vista->Pos;
  const ImVec2 p1(vista->Pos.x + vista->Size.x, vista->Pos.y + vista->Size.y);
  lista->AddRectFilled(p0, p1, IM_COL32(8, 9, 5, 255));
  if (!fondo_ || !fondo_->width || !fondo_->height || vista->Size.y <= 0.0f) {
    return;
  }
  const float proporcion_imagen = float(fondo_->width) / float(fondo_->height);
  const float proporcion_vista = vista->Size.x / vista->Size.y;
  ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
  if (proporcion_vista > proporcion_imagen) {
    const float v = proporcion_imagen / proporcion_vista;
    uv0.y = (1.0f - v) * 0.5f;
    uv1.y = 1.0f - uv0.y;
  } else {
    const float u = proporcion_vista / proporcion_imagen;
    uv0.x = (1.0f - u) * 0.5f;
    uv1.x = 1.0f - uv0.x;
  }
  lista->AddImage(reinterpret_cast<ImTextureID>(fondo_.get()), p0, p1, uv0, uv1);
  lista->AddRectFilled(p0, p1, IM_COL32(0, 0, 0, 105));
  const float alto = vista->Size.y;
  lista->AddRectFilledMultiColor(p0, ImVec2(p1.x, p0.y + alto * 0.30f), IM_COL32(0, 0, 0, 170),
                                 IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
  lista->AddRectFilledMultiColor(ImVec2(p0.x, p1.y - alto * 0.35f), p1, IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
                                 IM_COL32(0, 0, 0, 190), IM_COL32(0, 0, 0, 190));
}

void Lanzador::OnDraw(ImGuiIO& io) {
  if (arrancar_) {
    auto jugar = jugar_;
    const fs::path juego = estado_->juego;
    contexto_.CallInUIThreadDeferred([jugar, juego]() { jugar(juego); });
    // Its texts go with it: the fonts are made again with Latin letters only, and the CJK files are let go.
    g_solo_latin = true;
    if (imgui_drawer()) {
      imgui_drawer()->RequestFontRebuild();
    }
    Close();
    return;
  }
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  auto& e = *estado_;
  CargarTexturas();

  const ImGuiViewport* vista = ImGui::GetMainViewport();
  const float escala = std::clamp(vista->Size.y / 1080.0f, 0.55f, 2.0f);
  DibujarFondo(vista);

  Fuente(g_fuente, g_fuente ? kTamanoFuente * escala : ImGui::GetStyle().FontSizeBase * 2.0f * escala);
  int n_colores = 0, n_variables = 0;
  auto color = [&n_colores](ImGuiCol c, const ImVec4& v) {
    ImGui::PushStyleColor(c, v);
    ++n_colores;
  };
  // Whole pixels: with a fractional scale (window 1048 px high on the PC: 0.97) a combo's list, which ImGui
  // truncates to whole pixels, came out a fraction shorter than its contents and showed a scroll bar.
  auto variable = [&n_variables](ImGuiStyleVar s, const ImVec2& v) {
    ImGui::PushStyleVar(s, ImVec2(std::round(v.x), std::round(v.y)));
    ++n_variables;
  };
  auto variable1 = [&n_variables](ImGuiStyleVar s, float v) {
    ImGui::PushStyleVar(s, std::round(v));
    ++n_variables;
  };
  color(ImGuiCol_Text, ImVec4(0.95f, 0.95f, 0.92f, 1.0f));
  color(ImGuiCol_TextDisabled, ImVec4(0.66f, 0.67f, 0.60f, 1.0f));
  color(ImGuiCol_ChildBg, kPanel);
  color(ImGuiCol_Border, ImVec4(0.78f, 0.83f, 0.30f, 0.22f));
  color(ImGuiCol_Separator, ImVec4(0.78f, 0.83f, 0.30f, 0.28f));
  color(ImGuiCol_Button, ImVec4(0.17f, 0.18f, 0.11f, 0.94f));
  color(ImGuiCol_ButtonHovered, ImVec4(0.36f, 0.38f, 0.16f, 1.0f));
  color(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.53f, 0.20f, 1.0f));
  color(ImGuiCol_Header, ImVec4(0.30f, 0.32f, 0.13f, 0.85f));
  color(ImGuiCol_HeaderHovered, ImVec4(0.38f, 0.40f, 0.16f, 0.90f));
  color(ImGuiCol_HeaderActive, ImVec4(0.50f, 0.53f, 0.20f, 1.0f));
  color(ImGuiCol_FrameBg, ImVec4(0.22f, 0.23f, 0.15f, 1.0f));  // lighter than the panels: the check box shows
  color(ImGuiCol_FrameBgHovered, ImVec4(0.30f, 0.32f, 0.17f, 1.0f));
  color(ImGuiCol_FrameBgActive, ImVec4(0.38f, 0.40f, 0.19f, 1.0f));
  color(ImGuiCol_CheckMark, kAcento);
  color(ImGuiCol_PopupBg, ImVec4(0.06f, 0.065f, 0.04f, 0.98f));
  color(ImGuiCol_NavCursor, kAcentoClaro);
  color(ImGuiCol_ScrollbarBg, ImVec4(0.0f, 0.0f, 0.0f, 0.25f));
  color(ImGuiCol_ScrollbarGrab, ImVec4(0.36f, 0.38f, 0.17f, 0.85f));
  color(ImGuiCol_ScrollbarGrabHovered, ImVec4(0.48f, 0.51f, 0.21f, 1.0f));
  color(ImGuiCol_ScrollbarGrabActive, kAcentoOscuro);
  variable(ImGuiStyleVar_FramePadding, ImVec2(14.0f * escala, 9.0f * escala));
  variable(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f * escala, 10.0f * escala));
  variable(ImGuiStyleVar_WindowPadding, ImVec2(48.0f * escala, 32.0f * escala));
  variable1(ImGuiStyleVar_FrameRounding, 6.0f * escala);
  variable1(ImGuiStyleVar_ChildRounding, 10.0f * escala);
  variable1(ImGuiStyleVar_PopupRounding, 6.0f * escala);
  variable1(ImGuiStyleVar_GrabRounding, 4.0f * escala);
  variable1(ImGuiStyleVar_ScrollbarSize, 18.0f * escala);
  variable1(ImGuiStyleVar_ScrollbarRounding, 6.0f * escala);
  variable1(ImGuiStyleVar_WindowBorderSize, 0.0f);

  ImGui::SetNextWindowPos(vista->Pos);
  ImGui::SetNextWindowSize(vista->Size);
  if (primer_fotograma_) {
    ImGui::SetNextWindowFocus();
  }
  ImGui::Begin("##lanzador", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground);
  // The panels inside, with less padding than the window.
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(26.0f * escala), std::round(20.0f * escala)));

  // ---- header: icon, name, version ----
  const float lado_icono = 112.0f * escala;
  const float y_cabecera = ImGui::GetCursorPosY();
  if (icono_) {
    ImGui::Image(reinterpret_cast<ImTextureID>(icono_.get()), ImVec2(lado_icono, lado_icono));
    ImGui::SameLine(0.0f, 26.0f * escala);
  }
  ImGui::SetCursorPosY(y_cabecera + 10.0f * escala);
  ImGui::BeginGroup();
  Fuente(g_fuente_titulo, kTamanoTitulo * escala);
  ImGui::TextUnformatted("NFS Most Wanted Recompiled");
  ImGui::PopFont();
  Fuente(g_fuente_pequena, kTamanoPequena * escala);
  std::string subtitulo = std::string(Texto(Id::kMotorNativo)) + "  ·  Direct3D 12";
  if (!version_.empty()) {
    subtitulo += "  ·  " + tx::Formato(Id::kVersion, {version_});
  }
  ImGui::TextDisabled("%s", subtitulo.c_str());
  ImGui::PopFont();
  ImGui::EndGroup();

  // ---- language, at the right of the header ----
  {
    const char* automatico = Texto(Id::kIdiomaAuto);
    float ancho = ImGui::CalcTextSize(automatico).x;
    for (tx::Idioma i : tx::kOrdenSelector) {
      ancho = std::max(ancho, ImGui::CalcTextSize(tx::Nombre(i)).x);
    }
    ancho += ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight();
    const ImVec2 despues_cabecera = ImGui::GetCursorPos();
    const float derecha = ImGui::GetWindowWidth() - ImGui::GetCursorStartPos().x;
    ImGui::SetCursorPos(ImVec2(derecha - ancho, y_cabecera + 8.0f * escala));
    ImGui::BeginGroup();
    Fuente(g_fuente_pequena, kTamanoPequena * escala);
    ImGui::TextDisabled("%s", Texto(Id::kIdioma));
    ImGui::PopFont();
    ImGui::SetNextItemWidth(ancho);
    const bool es_automatico = tx::Elegido().empty();
    // HeightLarge: the 11 entries fit without a scroll bar (the default height shows 8).
    if (ImGui::BeginCombo("##idioma", es_automatico ? automatico : tx::Nombre(tx::Actual()),
                          ImGuiComboFlags_HeightLarge)) {
      if (ImGui::Selectable(automatico, es_automatico)) {
        idioma_pedido_ = std::string();
      }
      if (es_automatico) {
        ImGui::SetItemDefaultFocus();
      }
      for (tx::Idioma i : tx::kOrdenSelector) {
        const bool elegido = !es_automatico && tx::Elegido() == tx::Codigo(i);
        if (ImGui::Selectable(tx::Nombre(i), elegido)) {
          idioma_pedido_ = std::string(tx::Codigo(i));
        }
        if (elegido) {
          ImGui::SetItemDefaultFocus();
        }
      }
      ImGui::EndCombo();
    }
    ImGui::EndGroup();
    ImGui::SetCursorPos(despues_cabecera);
  }
  ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(), y_cabecera + lado_icono + 16.0f * escala));

  // ---- the game and Jugar ----
  bool arrancar_ahora = false;
  // NavFlattened: its buttons are part of the window's navigation, so from Jugar (where the focus starts) up goes
  // to the language and down to the tabs; as a child of its own the cross could not leave it without pressing B.
  ImGui::BeginChild("##juego", ImVec2(0, 0),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding |
                        ImGuiChildFlags_NavFlattened);
  Seccion(Texto(Id::kJuego));
  if (e.juego.empty()) {
    ImGui::TextDisabled("%s", Texto(Id::kNingunJuego));
  } else {
    ImGui::TextUnformatted(Utf8(e.juego).c_str());
  }
  if (e.comprobando) {
    ImGui::TextDisabled("%s", Texto(Id::kComprobandoPermiso));
  } else if (!e.juego.empty()) {
    ImGui::TextColored(e.juego_valido ? kBien : kMal, "%s", InfoJuego(tx::Actual()).c_str());
  }
  ImGui::Dummy(ImVec2(0.0f, 4.0f * escala));
  const bool puede_jugar = e.juego_valido && !e.preparando;
  ImGui::BeginDisabled(!puede_jugar);
  Fuente(g_fuente_titulo, 34.0f * escala);
  if (BotonAcento(("   " + std::string(Texto(Id::kJugar)) + "   ").c_str())) {
    arrancar_ahora = true;
  }
  ImGui::PopFont();
  if (primer_fotograma_ && e.juego_valido) {
    ImGui::SetKeyboardFocusHere(-1);
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  // Same height as Jugar, centred.
  const float alto_jugar = ImGui::GetItemRectSize().y;
  const float alto_boton = ImGui::GetFrameHeight();
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (alto_jugar - alto_boton) * 0.5f));
  if (ImGui::Button(Texto(Id::kExaminar))) {
    Examinar();
  }
  ImGui::SameLine();
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (alto_jugar - alto_boton) * 0.5f));
  if (ImGui::Checkbox(Texto(Id::kArrancarDirecto), &directo_)) {
    cuenta_atras_cancelada_ = true;
    GuardarEleccion();
  }

  // Start directly: three seconds to stop it with any key, button or mouse movement.
  if (e.preparando) {
    ImGui::TextColored(kAviso, "%s", e.partidas_mensaje.c_str());
  } else if (directo_ && !cuenta_atras_cancelada_ && e.juego_valido && !e.comprobando) {
    bool tecla = ImGui::IsAnyMouseDown() || io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
    for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END && !tecla; ++k) {
      tecla = ImGui::IsKeyPressed(ImGuiKey(k), false);
    }
    const double pasado =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - cuenta_atras_desde_).count();
    if (tecla && pasado > 0.3) {
      cuenta_atras_cancelada_ = true;
    } else if (pasado >= 3.0) {
      arrancar_ahora = true;
    } else {
      const long segundos = std::lround(std::max(0.0, 3.0 - pasado) + 0.49);
      ImGui::TextColored(kAviso, "%s", tx::Formato(Id::kArrancandoEn, {std::to_string(segundos)}).c_str());
    }
  } else if (!directo_ || e.comprobando) {
    cuenta_atras_desde_ = std::chrono::steady_clock::now();
  }
  ImGui::EndChild();

  ImGui::Dummy(ImVec2(0.0f, 2.0f * escala));

  // ---- tabs ----
  // LB/RB arrive as PageUp/PageDown (windowed_app_context_uwp.cpp).
  constexpr int kPestanas = 3;
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, false)) {
      pestana_forzada_ = std::max(0, pestana_ - 1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_PageDown, false)) {
      pestana_forzada_ = std::min(kPestanas - 1, pestana_ + 1);
    }
  }
  // Buttons instead of an ImGui tab bar: its tabs select on mouse press, and on UWP that press did not take (the
  // buttons, which act on release, do).
  {
    const char* nombres[kPestanas] = {Texto(Id::kPestanaJuego), Texto(Id::kPestanaGraficos),
                                      Texto(Id::kPestanaPartidas)};
    for (int i = 0; i < kPestanas; ++i) {
      if (i) {
        ImGui::SameLine();
      }
      if (BotonOpcion(nombres[i], pestana_ == i)) {
        pestana_ = i;
      }
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("  LB / RB");
    if (pestana_forzada_ >= 0) {
      pestana_ = pestana_forzada_;
      pestana_forzada_ = -1;
    }
    // Room for the help below, wrapped: in some languages it takes two lines.
    Fuente(g_fuente_pequena, kTamanoPequena * escala);
    const float alto_ayuda =
        ImGui::CalcTextSize(Texto(Id::kAyudaPie), nullptr, false, ImGui::GetContentRegionAvail().x).y;
    ImGui::PopFont();
    const float alto_pie = std::max(ImGui::GetTextLineHeightWithSpacing() * 1.4f,
                                    alto_ayuda + ImGui::GetStyle().ItemSpacing.y * 2.0f);
    ImGui::BeginChild("##contenido", ImVec2(0, -alto_pie), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    const bool sin_popup = !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    if (pestana_ == 0) {
      // B (Escape) goes up a folder, when no popup is open.
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && sin_popup) {
        Subir();
      }
      DibujarExplorador(escala);
    } else if (pestana_ == 1) {
      DibujarAjustes(escala);
    } else {
      // B (Escape) closes the list of drives or copies.
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && sin_popup) {
        e.modo_partidas = Estado::ModoPartidas::kNada;
      }
      DibujarPartidas(escala);
    }
    ImGui::EndChild();
  }

  Fuente(g_fuente_pequena, kTamanoPequena * escala);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextDisabled("%s", Texto(Id::kAyudaPie));
  ImGui::PopTextWrapPos();
  ImGui::PopFont();

  ImGui::PopStyleVar();  // the panels' padding
  ImGui::End();
  ImGui::PopStyleVar(n_variables);
  ImGui::PopStyleColor(n_colores);
  ImGui::PopFont();
  primer_fotograma_ = false;
  if (idioma_pedido_) {
    CambiarIdioma(*idioma_pedido_);
    idioma_pedido_.reset();
    GuardarEleccion();
  }
  if (arrancar_ahora) {
    Jugar();
  }
}

// ----------------------------------------------------------------------------------------------------------
//  Fonts
// ----------------------------------------------------------------------------------------------------------

// A face of C:\Windows\Fonts (indice: which one, in a .ttc).
struct Cara {
  const char* fichero;
  int indice;
};

// Latin letters: Segoe UI (the Xbox has it), or Arial.
constexpr Cara kLatina[] = {{"segoeui.ttf", 0}, {"arial.ttf", 0}};
constexpr Cara kLatinaNegrita[] = {{"segoeuib.ttf", 0}, {"seguisb.ttf", 0}, {"arialbd.ttf", 0}, {"segoeui.ttf", 0}};
// Japanese, Korean and Traditional Chinese: the UI faces of Windows (Yu Gothic UI, Malgun Gothic, Microsoft JhengHei
// UI), then older ones. Not checked on the Xbox: without any, the launcher goes in English (tx::UsarRespaldo).
constexpr Cara kJaponesa[] = {{"YuGothM.ttc", 1}, {"msgothic.ttc", 1}};
constexpr Cara kJaponesaNegrita[] = {{"YuGothB.ttc", 1}, {"YuGothM.ttc", 1}, {"msgothic.ttc", 1}};
constexpr Cara kCoreana[] = {{"malgun.ttf", 0}, {"gulim.ttc", 0}};
constexpr Cara kCoreanaNegrita[] = {{"malgunbd.ttf", 0}, {"malgun.ttf", 0}, {"gulim.ttc", 0}};
constexpr Cara kChina[] = {{"msjh.ttc", 1}, {"mingliu.ttc", 0}};
constexpr Cara kChinaNegrita[] = {{"msjhbd.ttc", 1}, {"msjh.ttc", 1}, {"mingliu.ttc", 0}};
// The names of the selector in every language (日本語, 한국어, 繁體中文): Malgun Gothic has the three.
constexpr Cara kNombres[] = {{"malgun.ttf", 0}, {"YuGothM.ttc", 1}, {"msjh.ttc", 1}};

std::string RutaFuente(const Cara& cara) {
  return std::string("C:\\Windows\\Fonts\\") + cara.fichero;
}

template <size_t N>
std::optional<Cara> Primera(const Cara (&caras)[N]) {
  for (const Cara& c : caras) {
    const DWORD atributos = GetFileAttributesA(RutaFuente(c).c_str());
    if (atributos != INVALID_FILE_ATTRIBUTES && !(atributos & FILE_ATTRIBUTE_DIRECTORY)) {
      return c;
    }
  }
  return std::nullopt;
}

// The font files, read once and shared by every size (FontDataOwnedByAtlas = false: ImGui keeps reading them while
// the atlas lives). CargarFuente only runs on an empty atlas (ImGuiDrawer::Initialize, or RequestFontRebuild after
// Clear()), so the files the new atlas does not use can go.
std::map<std::string, std::vector<char>> g_ficheros_fuente;

class Fuentes {
 public:
  explicit Fuentes(ImFontAtlas* atlas) : atlas_(atlas) { anteriores_.swap(g_ficheros_fuente); }

  ImFont* Agregar(const Cara& cara, float tamano, const ImWchar* rangos, bool mezclar) {
    std::vector<char>* datos = Datos(RutaFuente(cara));
    if (!datos) {
      return nullptr;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.FontNo = cara.indice;
    config.MergeMode = mezclar;
    // Oversampling makes small Latin text smoother; ImGui does without it above 36 px, and CJK glyphs, being many,
    // would take twice the atlas.
    config.OversampleH = !mezclar && tamano < 36.0f ? 2 : 1;
    config.OversampleV = 1;
    return atlas_->AddFontFromMemoryTTF(datos->data(), int(datos->size()), tamano, &config, rangos);
  }

 private:
  std::vector<char>* Datos(const std::string& ruta) {
    if (auto it = g_ficheros_fuente.find(ruta); it != g_ficheros_fuente.end()) {
      return &it->second;
    }
    std::vector<char> datos;
    if (auto it = anteriores_.find(ruta); it != anteriores_.end()) {
      datos = std::move(it->second);
    } else {
      std::ifstream f(ruta, std::ios::binary | std::ios::ate);
      const std::streamoff largo = f ? std::streamoff(f.tellg()) : 0;
      if (largo > 0) {
        datos.resize(size_t(largo));
        f.seekg(0);
        if (!f.read(datos.data(), largo)) {
          datos.clear();
        }
      }
    }
    if (datos.empty()) {
      REXLOG_WARN("[lanzador] no se pudo leer la fuente {}", ruta);
      return nullptr;
    }
    return &(g_ficheros_fuente[ruta] = std::move(datos));
  }

  ImFontAtlas* atlas_;
  std::map<std::string, std::vector<char>> anteriores_;
};

}  // namespace

void CargarFuente(ImFontAtlas* atlas) {
  // The language the launcher will be in: its fonts are made now, before it exists.
  static bool idioma_leido = false;
  if (!idioma_leido) {
    idioma_leido = true;
    try {
      tx::CargarElegido(fs::path(std::wstring(wst::ApplicationData::Current().LocalFolder().Path())) /
                        "lanzador.txt");
    } catch (const winrt::hresult_error& e) {
      REXLOG_WARN("[lanzador] sin LocalState para leer el idioma: {:08X}", uint32_t(e.code()));
    }
  }
  g_fuente = g_fuente_pequena = g_fuente_titulo = nullptr;
  Fuentes fuentes(atlas);
  const std::optional<Cara> latina = Primera(kLatina);
  if (!latina) {
    REXLOG_INFO("[lanzador] sin fuente del sistema: la de ImGui, aumentada");
    return;
  }
  const Cara negrita = Primera(kLatinaNegrita).value_or(*latina);

  // Japanese, Korean and Chinese need a font of their own.
  std::optional<Cara> cjk, cjk_negrita;
  if (!g_solo_latin && tx::EsCjk(tx::Actual())) {
    switch (tx::Actual()) {
      case tx::Idioma::kJa:
        cjk = Primera(kJaponesa);
        cjk_negrita = Primera(kJaponesaNegrita);
        break;
      case tx::Idioma::kKo:
        cjk = Primera(kCoreana);
        cjk_negrita = Primera(kCoreanaNegrita);
        break;
      default:
        cjk = Primera(kChina);
        cjk_negrita = Primera(kChinaNegrita);
        break;
    }
    if (!cjk) {
      REXLOG_WARN("[lanzador] no hay fuente para {} en el sistema: el lanzador va en ingles", tx::Codigo(tx::Actual()));
      tx::UsarRespaldo();
    }
  }
  const tx::Idioma idioma = tx::Actual();
  const std::optional<Cara> nombres = g_solo_latin ? std::nullopt : Primera(kNombres);

  // Only the glyphs the texts use go into the atlas (no RendererHasTextures: they are all baked beforehand), and
  // the arrays have to outlive the atlas's build, which comes after this function.
  static const ImWchar kLatinos[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2010, 0x2027, 0};
  static const ImWchar kPuntuacionCjk[] = {0x3000, 0x303F, 0xFF00, 0xFF60, 0xFFE0, 0xFFE6, 0};
  static const ImWchar kKana[] = {0x3040, 0x30FF, 0};
  static ImVector<ImWchar> rangos_texto, rangos_titulo;
  rangos_texto.clear();
  rangos_titulo.clear();
  {
    ImFontGlyphRangesBuilder rangos;
    rangos.AddRanges(kLatinos);
    if (!g_solo_latin) {
      for (int i = 0; i < int(Id::kCuantos); ++i) {
        rangos.AddText(Texto(Id(i), idioma));
      }
      for (tx::Idioma i : tx::kOrdenSelector) {
        rangos.AddText(tx::Nombre(i));
      }
      if (cjk) {
        rangos.AddRanges(kPuntuacionCjk);
        if (idioma == tx::Idioma::kJa) {
          rangos.AddRanges(kKana);  // drive and folder names come in kana too
        }
      }
    }
    rangos.BuildRanges(&rangos_texto);
  }
  {
    ImFontGlyphRangesBuilder rangos;
    static const ImWchar kTitulo[] = {0x0020, 0x00FF, 0};
    rangos.AddRanges(kTitulo);
    if (!g_solo_latin) {
      rangos.AddText(Texto(Id::kJugar, idioma));
    }
    rangos.BuildRanges(&rangos_titulo);
  }

  // Each font: the Latin face, then the language's own and the one for the names (where the first has no glyph,
  // the next one gives it).
  g_fuente = fuentes.Agregar(*latina, kTamanoFuente, rangos_texto.Data, false);
  if (!g_fuente) {
    REXLOG_INFO("[lanzador] sin fuente del sistema: la de ImGui, aumentada");
    return;
  }
  if (cjk) {
    fuentes.Agregar(*cjk, kTamanoFuente, rangos_texto.Data, true);
  }
  if (nombres && !(cjk && std::strcmp(cjk->fichero, nombres->fichero) == 0)) {
    fuentes.Agregar(*nombres, kTamanoFuente, rangos_texto.Data, true);
  }
  g_fuente_pequena = fuentes.Agregar(*latina, kTamanoPequena, rangos_texto.Data, false);
  if (cjk) {
    fuentes.Agregar(*cjk, kTamanoPequena, rangos_texto.Data, true);
  }
  // The title font last: nfsmw_marcador_fps takes the last font of the atlas.
  g_fuente_titulo = fuentes.Agregar(negrita, kTamanoTitulo, rangos_titulo.Data, false);
  if (cjk) {
    fuentes.Agregar(cjk_negrita.value_or(*cjk), kTamanoTitulo, rangos_titulo.Data, true);
  }
  REXLOG_INFO("[lanzador] fuentes: {} (titulos {}){}{}{}, idioma {}", latina->fichero, negrita.fichero,
              cjk ? std::string(" + ") + cjk->fichero : std::string(),
              cjk_negrita ? std::string(" / ") + cjk_negrita->fichero : std::string(),
              nombres ? std::string(", nombres ") + nombres->fichero : std::string(), tx::Codigo(idioma));
}

void Mostrar(rex::ui::ImGuiDrawer* drawer, rex::ui::WindowedAppContext& contexto, const fs::path& datos_usuario,
             const fs::path& config, const fs::path& sugerido, std::function<void(const fs::path&)> jugar) {
  // Deletes itself when closed (ImGuiDialog::Draw).
  new Lanzador(drawer, contexto, datos_usuario, config, sugerido, std::move(jugar));
}

}  // namespace nfsmw::lanzador
