// nfsmw - profile dump of the instrumented build for PGO.
//
// Only compiled with NFSMW_PGO=generar (CMakeLists.txt). For each object, GCC embeds in the executable the
// path NFSMW_PGO_DIR\CMakeFiles#...#fichero.gcda (NFSMW_PGO_DIR is the profile folder pgo/<edition> as a
// Windows path on the PC that compiles). That cannot be opened on the Switch, so the fopen --wrap redirects
// it to sdmc:/switch/nfsmw/pgo/CMakeFiles#...#fichero.gcda.
//
// The Switch does not always close the program cleanly (the HOME menu kills it), so the profile cannot be
// left for exit: a thread dumps it every 3 minutes and resets the counters. libgcov adds to whatever each
// .gcda already holds, so several dumps give the total for the run.
#if defined(NFSMW_PGO_GENERAR) && defined(__SWITCH__)

#include <switch.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>

extern "C" {
FILE* __real_fopen(const char* ruta, const char* modo);
void __gcov_dump(void);
void __gcov_reset(void);

FILE* __wrap_fopen(const char* ruta, const char* modo) {
  static constexpr char kPrefijo[] = NFSMW_PGO_DIR;
  if (ruta && std::strncmp(ruta, kPrefijo, sizeof(kPrefijo) - 1) == 0) {
    const char* resto = ruta + sizeof(kPrefijo) - 1;
    while (*resto == '\\' || *resto == '/') {
      ++resto;
    }
    std::string nueva = "sdmc:/switch/nfsmw/pgo/";
    for (; *resto; ++resto) {
      nueva += (*resto == '\\') ? '/' : *resto;
    }
    return __real_fopen(nueva.c_str(), modo);
  }
  return __real_fopen(ruta, modo);
}
}

namespace {
Thread g_hilo_pgo;

void HiloPgo(void*) {
  for (int volcado = 1;; ++volcado) {
    svcSleepThread(180LL * 1000 * 1000 * 1000);
    mkdir("sdmc:/switch/nfsmw/pgo", 0777);
    const u64 antes = armGetSystemTick();
    __gcov_dump();
    __gcov_reset();
    const double ms = double(armTicksToNs(armGetSystemTick() - antes)) / 1e6;
    if (FILE* f = __real_fopen("sdmc:/switch/nfsmw/pgo/volcados.txt", "a")) {
      std::fprintf(f, "volcado %d: %.0f ms\n", volcado, ms);
      std::fclose(f);
    }
  }
}

__attribute__((constructor)) void IniciarPgo() {
  // The game's normal priority (0x3B) on any core: it only works once every 3 minutes.
  if (R_SUCCEEDED(threadCreate(&g_hilo_pgo, HiloPgo, nullptr, nullptr, 64 * 1024, 0x3B, -2))) {
    threadStart(&g_hilo_pgo);
  }
}
}  // namespace

#endif

// UWP (Xbox One): clang's instrumentation (NFSMW_PGO_UWP=generar). The app is closed from the Device Portal or
// the console's menu, not with exit(), so the profile cannot wait for the end either. Tests go through the
// portal: a thread looks every second for two files that are uploaded to LocalState (the folder of rex.log):
//   pgo_reiniciar.txt  resets the counters (when the race starts: loads and menus are left out);
//   pgo_volcar.txt     writes them to LocalState\pgo\nfsmw_N.profraw.
// Each file is deleted once seen. The profraw files are merged on the PC with llvm-profdata merge.
#if defined(NFSMW_PGO_GENERAR_UWP)

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

extern "C" {
int __llvm_profile_write_file(void);
void __llvm_profile_set_filename(const char* nombre);
void __llvm_profile_reset_counters(void);
}

namespace {

std::filesystem::path CarpetaLocal() {
  const std::string registro = rex::cvar::GetFlagByName("log_file");
  return registro.empty() ? rex::filesystem::GetExecutableFolder()
                          : std::filesystem::path(rex::to_path(registro)).parent_path();
}

bool Consumir(const std::filesystem::path& ruta) {
  std::error_code error;
  if (!std::filesystem::exists(ruta, error)) {
    return false;
  }
  std::filesystem::remove(ruta, error);
  return true;
}

void HiloPgoUwp() {
  for (int volcado = 1;;) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    const std::filesystem::path carpeta = CarpetaLocal();
    if (Consumir(carpeta / "pgo_reiniciar.txt")) {
      __llvm_profile_reset_counters();
      REXLOG_INFO("[pgo] contadores a cero");
    }
    if (Consumir(carpeta / "pgo_volcar.txt")) {
      std::error_code error;
      std::filesystem::create_directories(carpeta / "pgo", error);
      const std::string ruta = (carpeta / "pgo" / ("nfsmw_" + std::to_string(volcado) + ".profraw")).string();
      __llvm_profile_set_filename(ruta.c_str());
      const auto antes = std::chrono::steady_clock::now();
      const int resultado = __llvm_profile_write_file();
      const double ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - antes).count();
      REXLOG_INFO("[pgo] volcado {} en {} ({:.0f} ms, resultado {})", volcado, ruta, ms, resultado);
      ++volcado;
    }
  }
}

// A static object's constructor: the thread starts before main and only reads the cvars once it runs.
struct IniciarPgoUwp {
  IniciarPgoUwp() { std::thread(HiloPgoUwp).detach(); }
} g_iniciar_pgo_uwp;

}  // namespace

#endif
