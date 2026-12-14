// nfsmw - the texts of the UWP launcher (Xbox One) in the languages of the Android launcher
// (android/app/src/main/res/values-*): Spanish, English, Portuguese (Brazil), Italian, German, French, Polish,
// Japanese, Korean and Traditional Chinese. The translations are Claude's, not reviewed by native speakers.
//
// The language is the console's (the display language, GetUserPreferredUILanguages) when it is one of these, English
// otherwise, or the one chosen in the launcher (idioma= in LocalState\lanzador.txt). The fonts depend on it: Japanese, Korean and Chinese
// need their own font and only the glyphs their texts use go into the ImGui atlas (nfsmw_lanzador_uwp.cpp).
//
// The texts and messages the launcher and nfsmw_partidas_uwp.cpp show come from here; the log stays in Spanish.

#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>

namespace nfsmw::textos {

enum class Idioma : uint8_t { kEs, kEn, kPt, kIt, kDe, kFr, kPl, kJa, kKo, kZhTw };
constexpr int kNumIdiomas = 10;

// The order of the selector, as on Android: the Latin-script ones by their own name, then Japanese, Korean and
// Chinese.
extern const Idioma kOrdenSelector[kNumIdiomas];

// Every text, in the order of the table in nfsmw_textos_uwp.cpp (a static_assert checks it).
enum class Id : uint16_t {
  // Header and language
  kMotorNativo,
  kVersion,
  kIdioma,
  kIdiomaAuto,
  // The game and Jugar
  kJuego,
  kNingunJuego,
  kComprobandoPermiso,
  kJugar,
  kExaminar,
  kArrancarDirecto,
  kArrancandoEn,
  kInfoNoSeEncuentra,
  kInfoCarpetaJuego,
  kInfoSinXex,
  kInfoImagen,
  kInfoNoEsImagen,
  kInfoNoSeAbre,
  // Tabs and footer
  kPestanaJuego,
  kPestanaGraficos,
  kPestanaPartidas,
  kAyudaPie,
  // Game browser
  kUnidades,
  kSubir,
  kEligeUnidad,
  kUsarCarpeta,
  kLeyendo,
  kCarpetaVacia,
  kEtiquetaUnidad,
  kEtiquetaCarpeta,
  kJuegoExtraido,
  kCarpetaApp,
  kUnidadLetra,
  kNoSeLeeCarpeta,
  kSinPermisoCarpeta,
  kSelectorNoDisponible,
  // Graphics
  kAjResolucion,
  kAjResolucionAyuda,
  kOpAutomatica,
  kOpMasRapida,
  kAjEscalado,
  kAjEscaladoAyuda,
  kOpBilineal,
  kOpSoloNitidez,
  kAjNitidez,
  kAjNitidezAyuda,
  kOpMaxima,
  kOpAltaDefecto,
  kOpMedia,
  kOpBaja,
  kAjLimiteFps,
  kAjLimiteFpsAyuda,
  kOpSinLimite,
  kAjAntialiasing,
  kAjAntialiasingAyuda,
  kAjResplandor,
  kAjFiltroColor,
  kAjPosproceso,
  kAjPosprocesoAyuda,
  kAjSombras,
  kAjSombrasAyuda,
  kOpRapida,
  kAjSombrasRefresco,
  kAjSombrasRefrescoAyuda,
  kOpCadaFotograma,
  kOpCadaDosFotogramas,
  kAjAnisotropico,
  kAjAnisotropicoAyuda,
  kOpDesactivado,
  kAjProporcion,
  kAjProporcionAyuda,
  kOpPrototipo,
  kAjMarcadorFps,
  kAjMarcadorFpsAyuda,
  kOpNo,
  kOpSi,
  kAjCpuGpu,
  kAjCpuGpuAyuda,
  kTodosAjustes,
  kCerrarAjustes,
  kMenuCompleto,
  // Values of the antialiasing, sky glow, colour filter and post-processing cvars
  kOpApagado,
  kOpOriginal,
  kOpNatural,
  kOpSuave,
  kOpCine,
  kOpSepia,
  kOpNoir,
  kOpFrio,
  kOpCalido,
  kOpVivo,
  kOpPersonalizado,
  // Saves tab
  kSecPartidas,
  kSinPartidas,
  kResumenPartidas,
  kEstanEn,
  kSecDonde,
  kSoloConsola,
  kConsolaYUsbNombre,
  kConsolaYUsb,
  kNotaUsbActivo,
  kNotaUsbInactivo,
  kSecCopias,
  kCopiarUsb,
  kCopiarConsola,
  kRestaurarCopia,
  kNotaCopias,
  kTrabajando,
  kComprobandoUsb,
  kCopiando,
  kRestaurando,
  kSoloConsolaHecho,
  kRestaurarPregunta,
  kDetalleConfirmar,
  kSiRestaurar,
  kCancelar,
  kEligeCopia,
  kEligeUsb,
  kEligeDestino,
  kBuscandoCopias,
  kBuscandoUsb,
  kSinCopias,
  kSinUsb,
  // Messages of the saves (nfsmw_partidas_uwp.cpp)
  kZipNoValido,
  kZipComprimido,
  kZipDanado,
  kDemasiadosFicheros,
  kNoSeLee,
  kCopiaGrande,
  kCopiaConIntruso,
  kCopiaVacia,
  kSinRespaldo,
  kNoSeEscribe,
  kAntesEstanEn,
  kRestaurado,
  kWindowsNoDeja,
  kUsbAunSinPartidas,
  kCopiaHechaConsola,
  kNoSeEncuentraUsb,
  kCopiaHechaEn,
  kNoSeEscribeUsb,
  kNoSeEncuentraUsbCopia,
  kCopiaYaNoEsta,
  kNoSeLeeCopiaUsb,
  kNoEstaUsb,
  kUsbSinPartidas,
  kNoSeLeenPartidasUsb,
  kEspejoUsb,
  kAlDia,
  kElUsb,
  kDondeConsola,
  // Plural of "partida" (one, few, many: only Polish tells the last two apart) and units
  kPartidas1,
  kPartidas2,
  kPartidas5,
  kKB,
  kMB,
  kGB,

  kCuantos
};

// The language chosen in the launcher: "" = automatic, or a code of Codigo(). An unknown code counts as automatic.
void Elegir(std::string_view codigo);
const std::string& Elegido();
// What the texts come out in now.
Idioma Actual();
// The automatic one: the first of the console's languages that is here; English if none is.
Idioma DelSistema();
// Reads idioma= from lanzador.txt: the fonts are made before the launcher exists, and they depend on the language.
void CargarElegido(const std::filesystem::path& lanzador_txt);
// The system has no font for the current language: English until another one is chosen (the choice is kept).
void UsarRespaldo();

const char* Codigo(Idioma idioma);  // "es", "zh-TW"
const char* Nombre(Idioma idioma);  // in its own language: "Español", "日本語"
bool EsCjk(Idioma idioma);

const char* Texto(Id id);
const char* Texto(Id id, Idioma idioma);
// The text with {0}, {1}... replaced by the arguments: a translation may put them in another order.
std::string Formato(Id id, std::initializer_list<std::string_view> argumentos);
std::string Formato(Idioma idioma, Id id, std::initializer_list<std::string_view> argumentos);
// "1 partida", "3 partidas" in the current language (Polish has three forms).
std::string Partidas(uint32_t n);
// "7,30" or "7.30": the decimal separator of the current language.
std::string Decimal(double valor, int decimales);
// The strftime pattern of a date and time in the current language.
const char* PatronFecha();

}  // namespace nfsmw::textos
