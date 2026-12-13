// nfsmw - sampling CPU profiler and stack dumper for the PC build (see nfsmw_perfil_pc.h).
//
// Careful with the pause (as in switch_perf.cpp): while a thread is suspended, nothing may be done that could
// take a lock that thread holds (no allocation, no stdio, no logger). Between SuspendThread and ResumeThread
// there are only system calls; samples go to a vector whose capacity was reserved beforehand.

#include "nfsmw_perfil_pc.h"
#include "nfsmw_nativo_sistema.h"

#if defined(_WIN32)

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#define PSAPI_VERSION 2  // K32EnumProcessModules and friends, in kernel32
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

REXCVAR_DEFINE_INT32(nfsmw_perfil_pc_desde_s, 0, "NFSMW",
                     "PC: muestrear la CPU de los hilos ocupados desde este segundo de vida del proceso "
                     "(0 = nunca; solo pruebas). Deja logs/perfil_pc.csv")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(nfsmw_perfil_pc_duracion_s, 20, "NFSMW",
                     "PC: segundos de muestreo de nfsmw_perfil_pc_desde_s")
    .range(1, 600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
/*
 * Heartbeat, for when the log stops at once and for good (not even the warnings, which are flushed immediately,
 * nor the 10 s [carga] line). This thread writes to its own file (logs/latido.txt) without going through the
 * log: if it stops at the same moment as the log, the whole process stopped (on the Xbox, 2026-12-12, that was a
 * crash: see the report below); if it goes on, the log is what got stuck. When the native renderer stops
 * presenting for 4 s it also dumps the stacks (logs/pilas_N.txt), again without logging first.
 */
REXCVAR_DEFINE_INT32(nfsmw_latido_ms, 0, "NFSMW",
                     "Solo pruebas: cada cuantos ms escribir una linea en logs/latido.txt sin pasar por el "
                     "log (0 = nunca)");
REXCVAR_DEFINE_INT32(nfsmw_perfil_pc_pilas_s, 0, "NFSMW",
                     "PC: volcar las pilas de todos los hilos en este segundo de vida del proceso (0 = nunca; "
                     "solo pruebas). Deja logs/pilas_N.txt; el vigilante tambien vuelca al ver el juego parado")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace nfsmw::perfil_pc {
namespace {

constexpr size_t kCandidatos = 6;     // stack addresses that fall inside a known module
constexpr size_t kPalabrasPila = 64;  // how many stack words are inspected per sample

struct Modulo {
  uint64_t base = 0;
  uint64_t tam = 0;
  std::string nombre;
  std::string ruta;
};

struct Hilo {
  DWORD id = 0;
  HANDLE h = nullptr;
  std::string nombre;
  uint64_t tiempo_prev = 0;  // 100 ns de CPU (usuario + nucleo)
  bool ocupado = false;
  uint64_t muestras = 0;
  double cpu_max = 0.0;
};

struct Muestra {
  uint32_t hilo = 0;
  uint64_t pc = 0;
  uint64_t cand[kCandidatos] = {};
};

std::atomic<bool> g_parar{false};
std::thread g_hilo;
std::thread g_hilo_pilas;
std::thread g_hilo_latido;
std::mutex g_volcado_mutex;
int g_volcados = 0;  // con g_volcado_mutex

std::string Utf8(const wchar_t* w) {
  if (!w || !*w) {
    return {};
  }
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) {
    return {};
  }
  std::string s(size_t(n - 1), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  return s;
}

std::string NombreHilo(HANDLE h) {
  using Fn = HRESULT(WINAPI*)(HANDLE, PWSTR*);
  static const Fn leer =
      reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription"));
  if (!leer) {
    return {};
  }
  PWSTR desc = nullptr;
  std::string nombre;
  if (SUCCEEDED(leer(h, &desc)) && desc) {
    nombre = Utf8(desc);
    LocalFree(desc);
  }
  return nombre;
}

// logs/ next to the exe; on UWP the package folder is read-only, so next to rex.log (LocalState).
std::filesystem::path CarpetaSalida() {
#if REX_PLATFORM_UWP
  const std::string registro = rex::cvar::GetFlagByName("log_file");
  if (!registro.empty()) {
    return std::filesystem::path(rex::to_path(registro)).parent_path() / "logs";
  }
#endif
  return rex::filesystem::GetExecutableFolder() / "logs";
}

double SegundosDeVida() {
  FILETIME creacion{}, salida{}, nucleo{}, usuario{};
  if (!GetProcessTimes(GetCurrentProcess(), &creacion, &salida, &nucleo, &usuario)) {
    return 0.0;
  }
  FILETIME ahora{};
  GetSystemTimeAsFileTime(&ahora);
  const uint64_t c = (uint64_t(creacion.dwHighDateTime) << 32) | creacion.dwLowDateTime;
  const uint64_t a = (uint64_t(ahora.dwHighDateTime) << 32) | ahora.dwLowDateTime;
  return a > c ? double(a - c) / 1e7 : 0.0;
}

std::vector<Modulo> ListarModulos() {
  std::vector<Modulo> modulos;
  HMODULE lista[1024];
  DWORD bytes = 0;
#if REX_PLATFORM_UWP
  // UWP (Xbox One): EnumProcessModules is not available to an app. The modules that matter are known by name;
  // the size comes from each one's PE header (SizeOfImage).
  (void)lista;
  (void)bytes;
  const wchar_t* const kNombres[] = {nullptr,           L"rexruntime.dll", L"ntdll.dll",     L"kernelbase.dll",
                                     L"kernel32.dll",   L"ucrtbase.dll",   L"vcruntime140_app.dll",
                                     L"msvcp140_app.dll", L"d3d12.dll",    L"xaudio2_9.dll", L"dxgi.dll"};
  for (const wchar_t* nombre : kNombres) {
    const HMODULE m = GetModuleHandleW(nombre);
    if (!m) {
      continue;
    }
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(m);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(m) + dos->e_lfanew);
    wchar_t ruta[MAX_PATH * 2] = {};
    GetModuleFileNameW(m, ruta, MAX_PATH * 2);
    const std::filesystem::path camino(ruta);
    modulos.push_back({uint64_t(uintptr_t(m)), uint64_t(nt->OptionalHeader.SizeOfImage),
                       rex::path_to_utf8(camino.filename()), rex::path_to_utf8(camino)});
  }
  std::sort(modulos.begin(), modulos.end(), [](const Modulo& a, const Modulo& b) { return a.base < b.base; });
  return modulos;
#else
  if (!EnumProcessModules(GetCurrentProcess(), lista, sizeof(lista), &bytes)) {
    return modulos;
  }
#endif
  for (DWORD i = 0; i < bytes / sizeof(HMODULE) && i < 1024; ++i) {
    MODULEINFO info{};
    char nombre[MAX_PATH] = {};
    char ruta[MAX_PATH * 2] = {};
    if (!GetModuleInformation(GetCurrentProcess(), lista[i], &info, sizeof(info))) {
      continue;
    }
    GetModuleBaseNameA(GetCurrentProcess(), lista[i], nombre, sizeof(nombre));
    GetModuleFileNameExA(GetCurrentProcess(), lista[i], ruta, sizeof(ruta));
    modulos.push_back({uint64_t(uintptr_t(info.lpBaseOfDll)), uint64_t(info.SizeOfImage), nombre, ruta});
  }
  std::sort(modulos.begin(), modulos.end(), [](const Modulo& a, const Modulo& b) { return a.base < b.base; });
  return modulos;
}

// Index of the module that contains the address, or -1.
int ModuloDe(const std::vector<Modulo>& modulos, uint64_t direccion) {
  auto it = std::upper_bound(modulos.begin(), modulos.end(), direccion,
                             [](uint64_t d, const Modulo& m) { return d < m.base; });
  if (it == modulos.begin()) {
    return -1;
  }
  --it;
  return direccion - it->base < it->tam ? int(it - modulos.begin()) : -1;
}

std::vector<Hilo> ListarHilos() {
  std::vector<Hilo> hilos;
  const HANDLE foto = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (foto == INVALID_HANDLE_VALUE) {
    return hilos;
  }
  THREADENTRY32 e{};
  e.dwSize = sizeof(e);
  const DWORD proceso = GetCurrentProcessId();
  const DWORD yo = GetCurrentThreadId();
  for (BOOL ok = Thread32First(foto, &e); ok; ok = Thread32Next(foto, &e)) {
    if (e.th32OwnerProcessID != proceso || e.th32ThreadID == yo) {
      continue;
    }
    const HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_LIMITED_INFORMATION,
                                FALSE, e.th32ThreadID);
    if (!h) {
      continue;
    }
    Hilo hilo;
    hilo.id = e.th32ThreadID;
    hilo.h = h;
    hilo.nombre = NombreHilo(h);
    hilos.push_back(std::move(hilo));
  }
  CloseHandle(foto);
  return hilos;
}

uint64_t TiempoCpu(HANDLE h) {
  FILETIME c{}, s{}, n{}, u{};
  if (!GetThreadTimes(h, &c, &s, &n, &u)) {
    return 0;
  }
  return ((uint64_t(n.dwHighDateTime) << 32) | n.dwLowDateTime) +
         ((uint64_t(u.dwHighDateTime) << 32) | u.dwLowDateTime);
}

void Bucle(int desde_s, int duracion_s, int numero_csv) {
  while (!g_parar.load() && SegundosDeVida() < double(desde_s)) {
    Sleep(200);
  }
  if (g_parar.load()) {
    return;
  }
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  HANDLE temporizador = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                              TIMER_ALL_ACCESS);
  const std::vector<Modulo> modulos = ListarModulos();
  std::vector<Hilo> hilos = ListarHilos();
  std::vector<Muestra> muestras;
  muestras.reserve(size_t(duracion_s) * 1000 * 8);

  const double inicio = SegundosDeVida();
  LARGE_INTEGER frecuencia{}, t0{}, t{};
  QueryPerformanceFrequency(&frecuencia);
  QueryPerformanceCounter(&t0);
  LONGLONG ultima_revision = t0.QuadPart - 2 * frecuencia.QuadPart;
  const LONGLONG fin = t0.QuadPart + LONGLONG(duracion_s) * frecuencia.QuadPart;
  uint64_t fallos_pausa = 0;
  uint64_t perdidas = 0;

  for (;;) {
    QueryPerformanceCounter(&t);
    if (g_parar.load() || t.QuadPart >= fin) {
      break;
    }
    // Every second: which threads are busy (more than 5 % of a core since the previous check).
    if (t.QuadPart - ultima_revision >= frecuencia.QuadPart) {
      const double segundos = double(t.QuadPart - ultima_revision) / double(frecuencia.QuadPart);
      for (Hilo& h : hilos) {
        const uint64_t cpu = TiempoCpu(h.h);
        const double fraccion = h.tiempo_prev && segundos < 10.0
                                    ? double(cpu - h.tiempo_prev) / 1e7 / segundos
                                    : 0.0;
        h.ocupado = fraccion > 0.05;
        h.cpu_max = std::max(h.cpu_max, fraccion);
        h.tiempo_prev = cpu;
      }
      ultima_revision = t.QuadPart;
    }
    for (size_t i = 0; i < hilos.size(); ++i) {
      Hilo& h = hilos[i];
      if (!h.ocupado) {
        continue;
      }
      if (muestras.size() == muestras.capacity()) {
        ++perdidas;  // no growth: no allocation inside the loop
        continue;
      }
      if (SuspendThread(h.h) == DWORD(-1)) {
        ++fallos_pausa;
        continue;
      }
      CONTEXT ctx{};
      ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
      const bool ok = GetThreadContext(h.h, &ctx) != 0;
      uint64_t pila[kPalabrasPila] = {};
      SIZE_T leidos = 0;
      if (ok) {
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(uintptr_t(ctx.Rsp)), pila,
                          sizeof(pila), &leidos);
      }
      ResumeThread(h.h);
      if (!ok) {
        continue;
      }
      Muestra m;
      m.hilo = uint32_t(i);
      m.pc = ctx.Rip;
      size_t n = 0;
      for (size_t k = 0; k < leidos / sizeof(uint64_t) && n < kCandidatos; ++k) {
        if (ModuloDe(modulos, pila[k]) >= 0) {
          m.cand[n++] = pila[k];
        }
      }
      muestras.push_back(m);
      ++h.muestras;
    }
    if (temporizador) {
      LARGE_INTEGER plazo{};
      plazo.QuadPart = -10000;  // 1 ms, relativo
      SetWaitableTimer(temporizador, &plazo, 0, nullptr, nullptr, FALSE);
      WaitForSingleObject(temporizador, 20);
    } else {
      Sleep(1);
    }
  }
  const double fin_s = SegundosDeVida();
  if (temporizador) {
    CloseHandle(temporizador);
  }

  // Everything that allocates or writes comes after sampling.
  const std::filesystem::path ruta =
      CarpetaSalida() / (numero_csv > 0 ? "perfil_pc_" + std::to_string(numero_csv) + ".csv" : "perfil_pc.csv");
  std::error_code ec;
  std::filesystem::create_directories(ruta.parent_path(), ec);
  std::FILE* f = _wfopen(ruta.c_str(), L"wb");
  if (f) {
    std::fprintf(f, "#muestreo;%.1f;%.1f;%zu\n", inicio, fin_s, muestras.size());
    for (size_t i = 0; i < modulos.size(); ++i) {
      // The PE timestamp, which the linker map also carries: tools/perfil_cpu.py checks it is the same build.
      const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(uintptr_t(modulos[i].base));
      const auto* nt =
          reinterpret_cast<const IMAGE_NT_HEADERS*>(reinterpret_cast<const uint8_t*>(dos) + dos->e_lfanew);
      std::fprintf(f, "#modulo;%zu;%s;%llX;%llX;%08lx\n", i, modulos[i].nombre.c_str(),
                   static_cast<unsigned long long>(modulos[i].base),
                   static_cast<unsigned long long>(modulos[i].tam),
                   static_cast<unsigned long>(nt->FileHeader.TimeDateStamp));
    }
    for (size_t i = 0; i < hilos.size(); ++i) {
      if (hilos[i].muestras) {
        std::fprintf(f, "#hilo;%zu;%lu;%s;%llu;%.3f\n", i, static_cast<unsigned long>(hilos[i].id),
                     hilos[i].nombre.c_str(), static_cast<unsigned long long>(hilos[i].muestras),
                     hilos[i].cpu_max);
      }
    }
    const auto escribir = [&](uint64_t d) {
      const int mod = ModuloDe(modulos, d);
      if (mod < 0) {
        std::fprintf(f, ";-;%llX", static_cast<unsigned long long>(d));
      } else {
        std::fprintf(f, ";%d;%llX", mod, static_cast<unsigned long long>(d - modulos[size_t(mod)].base));
      }
    };
    for (const Muestra& m : muestras) {
      std::fprintf(f, "%u", m.hilo);
      escribir(m.pc);
      for (size_t k = 0; k < kCandidatos && m.cand[k]; ++k) {
        escribir(m.cand[k]);
      }
      std::fputc('\n', f);
    }
    std::fclose(f);
  }
  REXLOG_INFO("[perfil_pc] {} muestras en {:.1f} s (de {:.1f} a {:.1f} s de vida), {} pausas fallidas, {} "
              "perdidas; {}",
              muestras.size(), fin_s - inicio, inicio, fin_s, fallos_pausa, perdidas,
              f ? ruta.string() : std::string("no se pudo escribir el fichero"));
  for (const Hilo& h : hilos) {
    if (h.muestras) {
      REXLOG_INFO("[perfil_pc] hilo {} \"{}\": {} muestras, CPU maxima {:.0f} %", h.id, h.nombre, h.muestras,
                  h.cpu_max * 100.0);
    }
  }
  for (Hilo& h : hilos) {
    CloseHandle(h.h);
  }
}

// --- Stack dump ------------------------------------------------------------------------------------------------
// For hangs (the ring thread can stop while the profiler above only sees busy threads). It suspends threads
// one at a time, copies their context and the top of their stack, and resumes them; with nobody suspended
// any more, it unwinds each copy with its module's unwind table (.pdata) and RtlVirtualUnwind, with the
// registers that point into the stack relocated to the copy. A blocked thread does not move, so its copy is
// its real stack; that of a thread that was running may come out truncated.

constexpr size_t kBytesPila = 256 * 1024;
constexpr size_t kMargenPila = 32 * 1024;  // RtlVirtualUnwind reads a bit above the frame it unwinds
constexpr size_t kMarcos = 48;

struct PilaCopiada {
  CONTEXT ctx{};
  std::vector<uint8_t> datos;
  size_t bytes = 0;
  bool ok = false;
};

// The module's .pdata entry for that address, read from the loaded image (without the locks of
// RtlLookupFunctionEntry, in case some thread held them).
const RUNTIME_FUNCTION* EntradaDesenrollado(const Modulo& m, uint64_t pc) {
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(uintptr_t(m.base));
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
    return nullptr;
  }
  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(uintptr_t(m.base + uint64_t(dos->e_lfanew)));
  if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
    return nullptr;
  }
  const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
  if (!dir.VirtualAddress || dir.Size < sizeof(RUNTIME_FUNCTION)) {
    return nullptr;
  }
  const auto* tabla = reinterpret_cast<const RUNTIME_FUNCTION*>(uintptr_t(m.base + dir.VirtualAddress));
  const uint32_t rva = uint32_t(pc - m.base);
  size_t lo = 0;
  size_t hi = dir.Size / sizeof(RUNTIME_FUNCTION);
  while (lo < hi) {
    const size_t mitad = lo + (hi - lo) / 2;
    if (rva < tabla[mitad].BeginAddress) {
      hi = mitad;
    } else if (rva >= tabla[mitad].EndAddress) {
      lo = mitad + 1;
    } else {
      const RUNTIME_FUNCTION* f = &tabla[mitad];
      if (f->UnwindData & 1) {  // indirect entry: points to another RUNTIME_FUNCTION
        f = reinterpret_cast<const RUNTIME_FUNCTION*>(uintptr_t(m.base + (f->UnwindData & ~DWORD(1))));
      }
      return f;
    }
  }
  return nullptr;
}

// One protected RtlVirtualUnwind step: an odd table or stack does not bring the game down. No objects with
// destructors (__try does not allow them).
bool PasoDesenrollado(uint64_t base, const RUNTIME_FUNCTION* f, CONTEXT* ctx) {
  __try {
    PVOID datos_manejador = nullptr;
    DWORD64 marco = 0;
    RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, ctx->Rip, const_cast<PRUNTIME_FUNCTION>(f), ctx,
                     &datos_manejador, &marco, nullptr);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

std::vector<uint64_t> Desenrollar(const PilaCopiada& p, const std::vector<Modulo>& modulos) {
  std::vector<uint64_t> marcos;
  if (!p.ok) {
    return marcos;
  }
  CONTEXT ctx = p.ctx;
  const uint64_t original = p.ctx.Rsp;
  const uint64_t copia = uint64_t(uintptr_t(p.datos.data()));
  const uint64_t bytes = p.bytes;
  const auto en_copia = [&](uint64_t d, uint64_t tam) { return d >= copia && d + tam <= copia + bytes; };
  // In UNWIND_INFO register number order (0 = RAX ... 15 = R15).
  const std::array<DWORD64*, 16> registros = {&ctx.Rax, &ctx.Rcx, &ctx.Rdx, &ctx.Rbx, &ctx.Rsp, &ctx.Rbp,
                                              &ctx.Rsi, &ctx.Rdi, &ctx.R8,  &ctx.R9,  &ctx.R10, &ctx.R11,
                                              &ctx.R12, &ctx.R13, &ctx.R14, &ctx.R15};
  const auto trasladar = [&] {
    for (DWORD64* r : registros) {
      if (*r >= original && *r < original + bytes) {
        *r = *r - original + copia;
      }
    }
  };
  trasladar();
  marcos.push_back(ctx.Rip);
  for (size_t k = 1; k < kMarcos && en_copia(ctx.Rsp, 8); ++k) {
    const int mod = ModuloDe(modulos, ctx.Rip);
    if (mod < 0) {
      break;
    }
    const Modulo& m = modulos[size_t(mod)];
    const RUNTIME_FUNCTION* f = EntradaDesenrollado(m, ctx.Rip);
    if (!f) {
      if (k != 1) {
        break;  // only the top frame can be a leaf function without .pdata
      }
      std::memcpy(&ctx.Rip, reinterpret_cast<const void*>(uintptr_t(ctx.Rsp)), 8);
      ctx.Rsp += 8;
    } else {
      const auto* info = reinterpret_cast<const uint8_t*>(uintptr_t(m.base + f->UnwindData));
      const uint8_t registro_marco = info[3] & 0x0F;
      const bool pasado_prologo = uint32_t(ctx.Rip - m.base) - f->BeginAddress >= info[1];
      if (registro_marco && pasado_prologo && !en_copia(*registros[registro_marco], 1)) {
        break;  // the frame is based on a register that does not point into the copy
      }
      if (!PasoDesenrollado(m.base, f, &ctx)) {
        break;
      }
    }
    if (!ctx.Rip) {
      break;
    }
    marcos.push_back(ctx.Rip);
    trasladar();  // non-volatile registers restored from the stack hold values from the original stack
  }
  return marcos;
}

}  // namespace

void VolcarPilas(const char* motivo) {
  std::lock_guard<std::mutex> cerrojo(g_volcado_mutex);
  const int numero = ++g_volcados;
  const std::vector<Modulo> modulos = ListarModulos();
  std::vector<Hilo> hilos = ListarHilos();
  std::vector<PilaCopiada> pilas(hilos.size());
  for (PilaCopiada& p : pilas) {
    p.datos.assign(kBytesPila + kMargenPila, 0);
  }
  const double vida = SegundosDeVida();
  for (size_t i = 0; i < hilos.size(); ++i) {
    PilaCopiada& p = pilas[i];
    if (SuspendThread(hilos[i].h) == DWORD(-1)) {
      continue;
    }
    p.ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    if (GetThreadContext(hilos[i].h, &p.ctx)) {
      p.ok = true;
      MEMORY_BASIC_INFORMATION region{};
      if (VirtualQuery(reinterpret_cast<LPCVOID>(uintptr_t(p.ctx.Rsp)), &region, sizeof(region))) {
        const uint64_t fin = uint64_t(uintptr_t(region.BaseAddress)) + region.RegionSize;
        const uint64_t pedir = fin > p.ctx.Rsp ? std::min<uint64_t>(fin - p.ctx.Rsp, kBytesPila) : 0;
        SIZE_T leidos = 0;
        if (pedir && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(uintptr_t(p.ctx.Rsp)),
                                       p.datos.data(), SIZE_T(pedir), &leidos)) {
          p.bytes = size_t(leidos);
        }
      }
    }
    ResumeThread(hilos[i].h);
  }

  // Nobody is suspended any more.
  const std::filesystem::path ruta =
      CarpetaSalida() / ("pilas_" + std::to_string(numero) + ".txt");
  std::error_code ec;
  std::filesystem::create_directories(ruta.parent_path(), ec);
  std::FILE* f = _wfopen(ruta.c_str(), L"wb");
  if (f) {
    std::fprintf(f, "#volcado;%s;%.1f;%zu\n", motivo, vida, hilos.size());
    for (size_t i = 0; i < modulos.size(); ++i) {
      std::fprintf(f, "#modulo;%zu;%s;%llX;%llX;%s\n", i, modulos[i].nombre.c_str(),
                   static_cast<unsigned long long>(modulos[i].base),
                   static_cast<unsigned long long>(modulos[i].tam), modulos[i].ruta.c_str());
    }
    for (size_t i = 0; i < hilos.size(); ++i) {
      const std::vector<uint64_t> marcos = Desenrollar(pilas[i], modulos);
      const unsigned long id = static_cast<unsigned long>(hilos[i].id);
      std::fprintf(f, "#hilo;%lu;%s;%d;%zu;%zu\n", id, hilos[i].nombre.c_str(), pilas[i].ok ? 1 : 0,
                   pilas[i].bytes, marcos.size());
      for (size_t k = 0; k < marcos.size(); ++k) {
        const int mod = ModuloDe(modulos, marcos[k]);
        if (mod < 0) {
          std::fprintf(f, "%lu;%zu;-;%llX\n", id, k, static_cast<unsigned long long>(marcos[k]));
        } else {
          std::fprintf(f, "%lu;%zu;%d;%llX\n", id, k, mod,
                       static_cast<unsigned long long>(marcos[k] - modulos[size_t(mod)].base));
        }
      }
    }
    std::fclose(f);
  }
  REXLOG_WARN("[perfil_pc] pilas de {} hilos volcadas ({}): {}", hilos.size(), motivo,
              f ? ruta.string() : std::string("no se pudo escribir el fichero"));
  for (Hilo& h : hilos) {
    CloseHandle(h.h);
  }
}

void BucleLatido(int cada_ms) {
  const std::filesystem::path ruta = CarpetaSalida() / "latido.txt";
  std::error_code ec;
  std::filesystem::create_directories(ruta.parent_path(), ec);
  std::FILE* f = _wfopen(ruta.c_str(), L"wb");
  if (!f) {
    return;
  }
  uint64_t swaps_anteriores = 0;
  double desde = 0.0;  // lifetime when the swaps stopped moving
  bool volcado = false;
  while (!g_parar.load()) {
    Sleep(DWORD(cada_ms));
    const double vida = SegundosDeVida();
    const uint64_t swaps = nfsmw::nativo::SwapsNativos();
    if (swaps != swaps_anteriores) {
      swaps_anteriores = swaps;
      desde = vida;
    }
    const std::string estado = nfsmw::nativo::DiagnosticoAnillo();
    std::fprintf(f, "%.2f s | %s\n", vida, estado.c_str());
    std::fflush(f);
    if (!volcado && swaps > 0 && vida - desde >= 4.0) {
      volcado = true;
      std::fprintf(f, "%.2f s | 4 s sin presentar: pilas volcadas\n", vida);
      std::fflush(f);
      VolcarPilas("latido: 4 s sin presentar");
    }
  }
  std::fclose(f);
}

/*
 * Crash report, without the log (logs/fallo_N.txt next to rex.log on UWP).
 *
 * On the Xbox a crash leaves nothing: no line in rex.log, no WER report, no dump in the portal. What is seen is the
 * process frozen at 0 % CPU with its working set growing (WER reading it), Dev Home showing the app as "Not
 * running", and then the process gone. This is the last handler in the vectored chain (the SDK's MMIO handler and
 * the floating point one in nfsmw_pc_coma_flotante.cpp go first and take what is theirs) plus the unhandled
 * exception filter. It writes with CreateFile2/WriteFile and a fixed buffer: the heap or the log lock may be what
 * broke. The stack is a raw scan (every value that falls inside a module), symbolized offline with the map.
 */
wchar_t g_ruta_fallo[MAX_PATH] = {};
std::atomic<int> g_fallos{0};

void EscribirFallo(const char* origen, EXCEPTION_POINTERS* ex) {
  const int numero = g_fallos.fetch_add(1) + 1;
  if (numero > 4 || !g_ruta_fallo[0]) {
    return;
  }
  wchar_t ruta[MAX_PATH + 16];
  _snwprintf_s(ruta, _TRUNCATE, L"%s%d.txt", g_ruta_fallo, numero);
  HANDLE f = CreateFile2(ruta, GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, nullptr);
  if (f == INVALID_HANDLE_VALUE) {
    return;
  }
  static char buf[256];
  const auto escribir = [f](const char* texto) {
    DWORD escritos = 0;
    WriteFile(f, texto, DWORD(std::strlen(texto)), &escritos, nullptr);
  };
  const auto modulo_de = [](uint64_t direccion, char* nombre, size_t tam, uint64_t& base) -> bool {
    HMODULE m = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(uintptr_t(direccion)), &m) ||
        !m) {
      return false;
    }
    char ruta_modulo[MAX_PATH] = "?";
    GetModuleFileNameA(m, ruta_modulo, MAX_PATH);
    const char* barra = std::strrchr(ruta_modulo, '\\');
    strncpy_s(nombre, tam, barra ? barra + 1 : ruta_modulo, _TRUNCATE);
    base = uint64_t(uintptr_t(m));
    return true;
  };
  char nombre[96];
  uint64_t base = 0;
  std::snprintf(buf, sizeof(buf), "#fallo;%s;%.2f s de vida;hilo %lu\n", origen, SegundosDeVida(),
                GetCurrentThreadId());
  escribir(buf);
  if (ex && ex->ExceptionRecord) {
    const EXCEPTION_RECORD& r = *ex->ExceptionRecord;
    const uint64_t dir = uint64_t(uintptr_t(r.ExceptionAddress));
    if (modulo_de(dir, nombre, sizeof(nombre), base)) {
      std::snprintf(buf, sizeof(buf), "codigo %08lX en %s+%llX (banderas %lX)", r.ExceptionCode, nombre,
                    (unsigned long long)(dir - base), r.ExceptionFlags);
    } else {
      std::snprintf(buf, sizeof(buf), "codigo %08lX en %llX (banderas %lX)", r.ExceptionCode,
                    (unsigned long long)dir, r.ExceptionFlags);
    }
    escribir(buf);
    for (DWORD i = 0; i < r.NumberParameters && i < 4; ++i) {
      std::snprintf(buf, sizeof(buf), " p%lu=%llX", i, (unsigned long long)r.ExceptionInformation[i]);
      escribir(buf);
    }
    escribir("\n");
  }
  if (ex && ex->ContextRecord) {
    const CONTEXT& c = *ex->ContextRecord;
    std::snprintf(buf, sizeof(buf),
                  "rip=%llX rsp=%llX rax=%llX rbx=%llX rcx=%llX rdx=%llX rsi=%llX rdi=%llX r8=%llX r9=%llX\n",
                  c.Rip, c.Rsp, c.Rax, c.Rbx, c.Rcx, c.Rdx, c.Rsi, c.Rdi, c.R8, c.R9);
    escribir(buf);
    std::snprintf(buf, sizeof(buf), "r10=%llX r11=%llX r12=%llX r13=%llX r14=%llX r15=%llX rbp=%llX\n", c.R10,
                  c.R11, c.R12, c.R13, c.R14, c.R15, c.Rbp);
    escribir(buf);
    // Raw stack scan of this thread (the one that crashed), up to the end of the stack region or 48 KB.
    MEMORY_BASIC_INFORMATION region{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(uintptr_t(c.Rsp)), &region, sizeof(region))) {
      const uint64_t fin = std::min<uint64_t>(uint64_t(uintptr_t(region.BaseAddress)) + region.RegionSize,
                                              c.Rsp + 48 * 1024);
      int vistos = 0;
      for (uint64_t p = c.Rsp & ~uint64_t(7); p + 8 <= fin && vistos < 80; p += 8) {
        const uint64_t v = *reinterpret_cast<const uint64_t*>(uintptr_t(p));
        if (v < 0x10000 || !modulo_de(v, nombre, sizeof(nombre), base)) {
          continue;
        }
        std::snprintf(buf, sizeof(buf), "pila +%llX: %s+%llX\n", (unsigned long long)(p - c.Rsp), nombre,
                      (unsigned long long)(v - base));
        escribir(buf);
        ++vistos;
      }
    }
  }
  FlushFileBuffers(f);
  CloseHandle(f);
}

LONG CALLBACK UltimoManejador(EXCEPTION_POINTERS* ex) {
  const DWORD codigo = ex->ExceptionRecord->ExceptionCode;
  // Only errors (0xC...), and not the ones the CRT or debuggers use as signals.
  if ((codigo & 0xF0000000u) == 0xC0000000u && codigo != 0xC0000008u /* invalid handle on close */) {
    EscribirFallo("excepcion (primera oportunidad, nadie antes la atendio)", ex);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI FiltroSinManejar(EXCEPTION_POINTERS* ex) {
  EscribirFallo("excepcion sin manejar", ex);
  return EXCEPTION_CONTINUE_SEARCH;
}

void AlAbortar(int) {
  EscribirFallo("abort()", nullptr);
}

void InstalarInformeDeFallos() {
  static bool instalado = false;
  if (instalado) {
    return;
  }
  instalado = true;
  const std::filesystem::path carpeta = CarpetaSalida();
  std::error_code ec;
  std::filesystem::create_directories(carpeta, ec);
  wcsncpy_s(g_ruta_fallo, (carpeta / "fallo_").c_str(), _TRUNCATE);
  AddVectoredExceptionHandler(0, &UltimoManejador);
  SetUnhandledExceptionFilter(&FiltroSinManejar);
  std::signal(SIGABRT, &AlAbortar);
}

void Arrancar() {
  g_parar.store(false);
  InstalarInformeDeFallos();
  const int latido_ms = REXCVAR_GET(nfsmw_latido_ms);
  if (latido_ms > 0 && !g_hilo_latido.joinable()) {
    g_hilo_latido = std::thread(BucleLatido, std::max(latido_ms, 50));
  }
  const int pilas_s = REXCVAR_GET(nfsmw_perfil_pc_pilas_s);
  if (pilas_s > 0 && !g_hilo_pilas.joinable()) {
    g_hilo_pilas = std::thread([pilas_s] {
      while (!g_parar.load() && SegundosDeVida() < double(pilas_s)) {
        Sleep(200);
      }
      if (!g_parar.load()) {
        VolcarPilas("nfsmw_perfil_pc_pilas_s");
      }
    });
  }
  const int desde_s = REXCVAR_GET(nfsmw_perfil_pc_desde_s);
  if (desde_s <= 0 || g_hilo.joinable()) {
    return;
  }
  g_hilo = std::thread(Bucle, desde_s, int(REXCVAR_GET(nfsmw_perfil_pc_duracion_s)), 0);
  REXLOG_INFO("[perfil_pc] muestreo de CPU desde {} s de vida del proceso, {} s", desde_s,
              int(REXCVAR_GET(nfsmw_perfil_pc_duracion_s)));
}

void Disparar() {
  static std::atomic<bool> midiendo{false};
  static int numero = 0;
  if (midiendo.exchange(true)) {
    REXLOG_INFO("[perfil_pc] ya hay un muestreo en marcha");
    return;
  }
  const int duracion_s = REXCVAR_GET(nfsmw_perfil_pc_duracion_s);
  const int n = ++numero;
  REXLOG_INFO("[perfil_pc] muestreo de CPU {} durante {} s (F6 / Vista + Y)", n, duracion_s);
  // Detached: it ends by itself after duracion_s, or earlier when Parar sets g_parar.
  std::thread([duracion_s, n] {
    Bucle(0, duracion_s, n);
    midiendo.store(false);
  }).detach();
}

void Parar() {
  g_parar.store(true);
  if (g_hilo.joinable()) {
    g_hilo.join();
  }
  if (g_hilo_pilas.joinable()) {
    g_hilo_pilas.join();
  }
  if (g_hilo_latido.joinable()) {
    g_hilo_latido.join();
  }
}

}  // namespace nfsmw::perfil_pc

#endif  // _WIN32
