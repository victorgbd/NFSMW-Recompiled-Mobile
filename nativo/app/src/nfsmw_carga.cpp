// CPU and GPU load: see nfsmw_carga.h.

#include "nfsmw_carga.h"

#include <rex/cvar.h>
#include <rex/platform.h>
#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// After windows.h.
#include <tlhelp32.h>
#elif defined(__linux__)
#include <dirent.h>
#include <time.h>
#include <unistd.h>
#endif

REXCVAR_DEFINE_INT32(nfsmw_log_carga_s, REX_PLATFORM_UWP ? 10 : 0, "Graficos",
                     "Cada cuantos segundos se escribe en el registro una linea con los fps, la CPU, los hilos que mas "
                     "consumen y la GPU (0 = nunca). Por defecto 10 en la Xbox")
    .range(0, 3600)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

/*
 * The threads that set the frame pace, on one L2 module.
 *
 * The One's Jaguar is two modules of 4 cores, each with its own 2 MB L2; a line that lives in the other module's L2
 * costs about as much as going to memory. The game gets logical processors 2-7 (0 and 1 are the system's): one
 * module whole (4-7) and half of the other (2-3). In a race four threads run at 75-93 %, and three of them hand
 * data to each other all the time: the Main XThread (the executor of the frame handoff) writes the ring that the
 * ring thread reads, and receives the command list from the preparer. Windows spreads them over the 6 cores as it
 * likes, so those handoffs often cross modules.
 *
 *   1 = those three on the module with the most usable cores (CPU sets: a preference, the scheduler can still use
 *       other cores if those are busy; and other threads can still run on them).
 *   2 = also, every other thread of the process (by default) on the remaining usable cores, so that they leave the
 *       module to the three. Includes the fourth heavy thread (F80000B4), audio, the interface and the D3D12 copy
 *       workers: 2 cores for all of them.
 * Measured on the One (12/12, the same race with the AI driving, two runs each): mode 0 42.4 fps, mode 1 45.8 and
 * 45.6, mode 2 47.1 and 46.5. Mode 2 is the default. Pinning each of the three to a core of its own was worse
 * (42.3): threads created before SetProcessDefaultCpuSets keep every core and take it from the pinned thread,
 * which cannot move.
 * Logged when each thread is placed ("[carga] afinidad").
 */
REXCVAR_DEFINE_INT32(nfsmw_afinidad_hilos, REX_PLATFORM_UWP ? 2 : 0, "NFSMW",
                     "Xbox (07/12): 0 = Windows reparte los hilos como quiere; 1 = el Main XThread, el hilo que "
                     "prepara el fotograma y el del anillo en el mismo modulo de L2 (nucleos 4-7 de la One); 2 = "
                     "ademas, el resto de hilos del proceso en los demas nucleos (2-3)")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

extern std::atomic<uint64_t> g_nfsmw_fotogramas_juego;

namespace nfsmw::carga {
namespace {

std::atomic<uint64_t> g_gpu_ns{0};
std::atomic<bool> g_gpu_activa{false};

int64_t AhoraNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

struct EstadoHilo {
  uint64_t cpu_ns = 0;
  uint32_t visto = 0;  // generation of the last sample that found it
  std::string nombre;
#if defined(_WIN32)
  HANDLE handle = nullptr;
#endif
};

using MapaHilos = std::unordered_map<uint32_t, EstadoHilo>;

/*
 * The cores the process can really use, the divisor of "CPU %".
 *
 * hardware_concurrency() gives the 8 of the One, but a UWP game does not get all 8: the system keeps cores for
 * itself. With the 8, a game limited by one thread showed "CPU 36 %" while the threads that set the pace were at
 * 90-97 %. On Windows the CPU sets say which logical processors are allocated to another process (Allocated
 * without AllocatedToTargetProcess): those are taken out. Logged once with every set, to see what the console
 * really reserves. A shared core that the system lends at 50-80 % still counts as a whole one.
 *
 * Measured on the One (07/12): 8 sets, logical processors 0 and 1 allocated to another process (the system),
 * 2-7 to this one: 6 cores.
 */
struct CpuSets {
  uint32_t usables = 0;
  // Usable CPU set ids, split by L2 module (LastLevelCacheIndex): `pesados` is the module with the most usable
  // cores (on the One, logical processors 4-7), `ligeros` the other usable ones (2-3). See nfsmw_afinidad_hilos.
  std::vector<unsigned long> pesados;
  std::vector<unsigned long> ligeros;
};

const CpuSets& LeerCpuSets() {
  static const CpuSets cpu = [] {
    CpuSets c;
    const uint32_t por_defecto = std::max(1u, std::thread::hardware_concurrency());
    c.usables = por_defecto;
#if defined(_WIN32)
    ULONG bytes = 0;
    GetSystemCpuSetInformation(nullptr, 0, &bytes, GetCurrentProcess(), 0);
    if (!bytes) {
      REXLOG_INFO("[carga] nucleos: sin CPU sets, se usan los {} de hardware_concurrency", por_defecto);
      return c;
    }
    std::vector<uint8_t> datos(bytes);
    auto* info = reinterpret_cast<SYSTEM_CPU_SET_INFORMATION*>(datos.data());
    if (!GetSystemCpuSetInformation(info, bytes, &bytes, GetCurrentProcess(), 0)) {
      REXLOG_INFO("[carga] nucleos: GetSystemCpuSetInformation fallo ({}), se usan los {} de hardware_concurrency",
                  GetLastError(), por_defecto);
      return c;
    }
    uint32_t total = 0, usables = 0, propios = 0, aparcados = 0, ajenos = 0;
    std::string lista;
    std::vector<std::pair<uint32_t, unsigned long>> por_modulo;  // (L2 module, id) of the usable ones
    for (ULONG pos = 0; pos + sizeof(DWORD) * 2 <= bytes;) {
      const auto* e = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(datos.data() + pos);
      if (!e->Size) {
        break;
      }
      if (e->Type == CpuSetInformation) {
        const auto& cs = e->CpuSet;
        ++total;
        const bool ajeno = cs.Allocated && !cs.AllocatedToTargetProcess;
        ajenos += ajeno ? 1 : 0;
        usables += ajeno ? 0 : 1;
        propios += cs.AllocatedToTargetProcess ? 1 : 0;
        aparcados += cs.Parked ? 1 : 0;
        if (!ajeno) {
          por_modulo.emplace_back(cs.LastLevelCacheIndex, (unsigned long)cs.Id);
        }
        char trozo[112];
        std::snprintf(trozo, sizeof(trozo), " [id %lu lp %u nucleo %u L2 %u clase %u%s%s%s%s]", (unsigned long)cs.Id,
                      cs.LogicalProcessorIndex, cs.CoreIndex, cs.LastLevelCacheIndex, cs.EfficiencyClass,
                      cs.Parked ? " aparcado" : "", cs.Allocated ? " asignado" : "",
                      cs.AllocatedToTargetProcess ? " a este proceso" : "", cs.RealTime ? " tiempo real" : "");
        lista += trozo;
      }
      pos += e->Size;
    }
    REXLOG_INFO("[carga] nucleos: {} CPU sets, {} usables por este proceso ({} asignados a el, {} a otro, {} "
                "aparcados ahora); hardware_concurrency {}:{}",
                total, usables, propios, ajenos, aparcados, por_defecto, lista);
    if (usables) {
      c.usables = usables;
    }
    // The module with the most usable cores (the highest one on a tie) is the heavy threads'.
    std::unordered_map<uint32_t, uint32_t> cuenta;
    for (const auto& [m, id] : por_modulo) ++cuenta[m];
    uint32_t mejor = UINT32_MAX, mejor_n = 0;
    for (const auto& [m, n] : cuenta) {
      if (n > mejor_n || (n == mejor_n && m > mejor)) {
        mejor = m;
        mejor_n = n;
      }
    }
    for (const auto& [m, id] : por_modulo) {
      (m == mejor ? c.pesados : c.ligeros).push_back(id);
    }
#endif
    return c;
  }();
  return cpu;
}

uint32_t NucleosDelProceso() { return LeerCpuSets().usables; }

// One thread as read in this sample: id and CPU time so far.
struct Lectura {
  uint32_t id;
  uint64_t cpu_ns;
};

#if defined(_WIN32)

uint64_t A100ns(const FILETIME& t) { return (uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

bool CpuProceso(uint64_t& ns) {
  FILETIME creacion, salida, nucleo, usuario;
  if (!GetProcessTimes(GetCurrentProcess(), &creacion, &salida, &nucleo, &usuario)) {
    return false;
  }
  ns = (A100ns(nucleo) + A100ns(usuario)) * 100;
  return true;
}

std::string NombreHilo(HANDLE handle, uint32_t id) {
  PWSTR descripcion = nullptr;
  std::string nombre;
  if (handle && SUCCEEDED(GetThreadDescription(handle, &descripcion)) && descripcion) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, descripcion, -1, nullptr, 0, nullptr, nullptr);
    if (n > 1) {
      nombre.resize(size_t(n - 1));
      WideCharToMultiByte(CP_UTF8, 0, descripcion, -1, nombre.data(), n, nullptr, nullptr);
    }
    LocalFree(descripcion);
  }
  return nombre.empty() ? "hilo " + std::to_string(id) : nombre;
}

void LeerHilos(MapaHilos& hilos, std::vector<Lectura>& lecturas) {
  const HANDLE foto = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
  if (foto == INVALID_HANDLE_VALUE) {
    return;
  }
  const DWORD proceso = GetCurrentProcessId();
  THREADENTRY32 entrada = {};
  entrada.dwSize = sizeof(entrada);
  for (BOOL hay = Thread32First(foto, &entrada); hay; hay = Thread32Next(foto, &entrada)) {
    if (entrada.th32OwnerProcessID != proceso) {
      continue;
    }
    const uint32_t id = entrada.th32ThreadID;
    EstadoHilo& estado = hilos[id];
    if (!estado.handle) {
      estado.handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
      if (!estado.handle) {
        continue;
      }
    }
    FILETIME creacion, salida, nucleo, usuario;
    if (GetThreadTimes(estado.handle, &creacion, &salida, &nucleo, &usuario)) {
      lecturas.push_back({id, (A100ns(nucleo) + A100ns(usuario)) * 100});
    }
  }
  CloseHandle(foto);
}

void Soltar(EstadoHilo& estado) {
  if (estado.handle) {
    CloseHandle(estado.handle);
  }
}

std::string Nombre(uint32_t id, EstadoHilo& estado) {
  // Read again every time it is shown: the SDK names its threads after they start.
  estado.nombre = NombreHilo(estado.handle, id);
  return estado.nombre;
}

#elif defined(__linux__)

bool CpuProceso(uint64_t& ns) {
  timespec t;
  if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t) != 0) {
    return false;
  }
  ns = uint64_t(t.tv_sec) * 1'000'000'000ull + uint64_t(t.tv_nsec);
  return true;
}

// /proc/self/task/<id>/stat: "id (name) state ... utime stime ...", utime and stime are fields 14 and 15.
bool LeerStat(uint32_t id, uint64_t& ns, std::string* nombre) {
  char ruta[64];
  std::snprintf(ruta, sizeof(ruta), "/proc/self/task/%u/stat", id);
  FILE* f = std::fopen(ruta, "r");
  if (!f) {
    return false;
  }
  char linea[1024];
  const size_t n = std::fread(linea, 1, sizeof(linea) - 1, f);
  std::fclose(f);
  linea[n] = '\0';
  const char* abre = std::strchr(linea, '(');
  const char* cierra = std::strrchr(linea, ')');
  if (!abre || !cierra || cierra < abre) {
    return false;
  }
  if (nombre) {
    nombre->assign(abre + 1, cierra);
  }
  // After ") ": field 3 (state) is token 0, so utime (14) is token 11 and stime (15) token 12.
  const char* p = cierra + 1;
  uint64_t utime = 0, stime = 0;
  for (int token = 0; token <= 12 && *p; ++token) {
    while (*p == ' ') ++p;
    char* fin = nullptr;
    const unsigned long long valor = std::strtoull(p, &fin, 10);
    if (token == 11) utime = valor;
    if (token == 12) stime = valor;
    while (*p && *p != ' ') ++p;
  }
  static const long tics = sysconf(_SC_CLK_TCK) > 0 ? sysconf(_SC_CLK_TCK) : 100;
  ns = (utime + stime) * (1'000'000'000ull / uint64_t(tics));
  return true;
}

void LeerHilos(MapaHilos& hilos, std::vector<Lectura>& lecturas) {
  DIR* dir = opendir("/proc/self/task");
  if (!dir) {
    return;
  }
  while (const dirent* e = readdir(dir)) {
    char* fin = nullptr;
    const unsigned long id = std::strtoul(e->d_name, &fin, 10);
    if (!id || (fin && *fin)) {
      continue;
    }
    uint64_t ns = 0;
    if (LeerStat(uint32_t(id), ns, nullptr)) {
      hilos[uint32_t(id)];
      lecturas.push_back({uint32_t(id), ns});
    }
  }
  closedir(dir);
}

void Soltar(EstadoHilo&) {}

std::string Nombre(uint32_t id, EstadoHilo& estado) {
  uint64_t ns = 0;
  std::string nombre;
  if (LeerStat(id, ns, &nombre) && !nombre.empty()) {
    estado.nombre = nombre;
  }
  return estado.nombre.empty() ? "hilo " + std::to_string(id) : estado.nombre;
}

#else  // no CPU reading on this platform (iOS, Switch)

bool CpuProceso(uint64_t&) { return false; }
void LeerHilos(MapaHilos&, std::vector<Lectura>&) {}
void Soltar(EstadoHilo&) {}
std::string Nombre(uint32_t id, EstadoHilo&) { return "hilo " + std::to_string(id); }

#endif

}  // namespace

struct Medidor::Estado {
  MapaHilos hilos;
  uint32_t generacion = 0;
  int64_t pared_ns = 0;
  uint64_t proceso_ns = 0;
  uint64_t gpu_ns = 0;
};

Medidor::Medidor() : e_(std::make_unique<Estado>()) {}

Medidor::~Medidor() {
  for (auto& [id, estado] : e_->hilos) {
    Soltar(estado);
  }
}

void SumarGpu(uint64_t ns) {
  g_gpu_ns.fetch_add(ns, std::memory_order_relaxed);
  g_gpu_activa.store(true, std::memory_order_relaxed);
}

Muestra Medidor::Medir(size_t hilos_maximos) {
  Muestra m;
  Estado& e = *e_;
  const int64_t ahora = AhoraNs();
  const uint64_t gpu = g_gpu_ns.load(std::memory_order_relaxed);
  uint64_t proceso = 0;
  const bool hay_proceso = CpuProceso(proceso);
  ++e.generacion;
  std::vector<Lectura> lecturas;
  LeerHilos(e.hilos, lecturas);

  const bool primera = e.pared_ns == 0;
  const double pared = double(ahora - e.pared_ns);
  std::vector<std::pair<uint64_t, uint32_t>> cargas;  // (ns in the interval, id)
  for (const Lectura& l : lecturas) {
    EstadoHilo& estado = e.hilos[l.id];
    // Only threads that were there in the previous sample: a new one has no interval yet.
    if (estado.visto == e.generacion - 1 && l.cpu_ns >= estado.cpu_ns) {
      cargas.emplace_back(l.cpu_ns - estado.cpu_ns, l.id);
    }
    estado.cpu_ns = l.cpu_ns;
    estado.visto = e.generacion;
  }
  for (auto it = e.hilos.begin(); it != e.hilos.end();) {
    if (it->second.visto != e.generacion) {
      Soltar(it->second);
      it = e.hilos.erase(it);
    } else {
      ++it;
    }
  }

  if (!primera && pared > 0.0) {
    m.intervalo_ns = pared;
    const uint32_t nucleos = NucleosDelProceso();
    if (hay_proceso && proceso >= e.proceso_ns) {
      m.cpu_valida = true;
      m.nucleos = nucleos;
      m.nucleos_usados = float(double(proceso - e.proceso_ns) / pared);
      m.cpu_total = std::min(100.0f, 100.0f * m.nucleos_usados / float(nucleos));
    }
    const size_t n = std::min(hilos_maximos, cargas.size());
    std::partial_sort(cargas.begin(), cargas.begin() + n, cargas.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });
    for (size_t i = 0; i < n; ++i) {
      const uint32_t id = cargas[i].second;
      m.hilos.push_back({Nombre(id, e.hilos[id]), std::min(100.0f, float(100.0 * double(cargas[i].first) / pared))});
    }
    if (g_gpu_activa.load(std::memory_order_relaxed) && gpu >= e.gpu_ns) {
      m.gpu_valida = true;
      m.gpu_ns = double(gpu - e.gpu_ns);
      m.gpu = std::min(100.0f, float(100.0 * m.gpu_ns / pared));
    }
  }
  e.pared_ns = ahora;
  e.proceso_ns = proceso;
  e.gpu_ns = gpu;
  return m;
}

}  // namespace nfsmw::carga

namespace nfsmw::carga {

void NombrarHiloActual(const char* nombre) {
#if defined(_WIN32)
  std::wstring ancho(nombre, nombre + std::strlen(nombre));  // ASCII names only
  SetThreadDescription(GetCurrentThread(), ancho.c_str());
#else
  (void)nombre;
#endif
}

void IniciarRegistro() {
  const int32_t cada_s = REXCVAR_GET(nfsmw_log_carga_s);
  static std::atomic<bool> iniciado{false};
  if (cada_s <= 0 || iniciado.exchange(true)) {
    return;
  }
  REXLOG_INFO("[carga] cada {} s: fps, CPU (del proceso; cada hilo en % de un nucleo) y GPU", cada_s);
  // Detached: it only reads counters and writes to the log, and dies with the process.
  std::thread([cada_s] {
    NombrarHiloActual("registro de carga");
    Medidor medidor;
    medidor.Medir(0);
    uint64_t fotogramas = g_nfsmw_fotogramas_juego.load(std::memory_order_relaxed);
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(cada_s));
      const Muestra m = medidor.Medir(6);
      const uint64_t ahora = g_nfsmw_fotogramas_juego.load(std::memory_order_relaxed);
      const double fps = m.intervalo_ns > 0.0 ? double(ahora - fotogramas) * 1e9 / m.intervalo_ns : 0.0;
      fotogramas = ahora;
      std::string linea;
      char trozo[160];
      std::snprintf(trozo, sizeof(trozo), "[carga] %.1f fps", fps);
      linea += trozo;
      if (m.cpu_valida) {
        std::snprintf(trozo, sizeof(trozo), " | CPU %.0f %% (%.1f de %u nucleos)", m.cpu_total, m.nucleos_usados,
                      m.nucleos);
        linea += trozo;
      }
      if (m.gpu_valida) {
        std::snprintf(trozo, sizeof(trozo), " | GPU %.0f %%", m.gpu);
        linea += trozo;
        if (fps > 0.5) {
          std::snprintf(trozo, sizeof(trozo), " %.1f ms/fotograma",
                        m.gpu_ns / 1e6 / (fps * m.intervalo_ns / 1e9));
          linea += trozo;
        }
      }
      if (!m.hilos.empty()) {
        linea += " | hilos:";
        for (size_t i = 0; i < m.hilos.size(); ++i) {
          std::snprintf(trozo, sizeof(trozo), "%s %.0f %% %s", i ? "," : "", m.hilos[i].porcentaje,
                        m.hilos[i].nombre.c_str());
          linea += trozo;
        }
      }
      REXLOG_INFO("{}", linea);
    }
  }).detach();
}

void HiloPesado(const char* quien) {
  const int32_t modo = REXCVAR_GET(nfsmw_afinidad_hilos);
  if (modo <= 0) {
    return;
  }
#if defined(_WIN32)
  const CpuSets& c = LeerCpuSets();
  if (c.pesados.empty()) {
    return;
  }
  static std::once_flag resto;
  std::call_once(resto, [&] {
    if (modo >= 2 && !c.ligeros.empty()) {
      const BOOL ok = SetProcessDefaultCpuSets(GetCurrentProcess(), c.ligeros.data(), ULONG(c.ligeros.size()));
      REXLOG_INFO("[carga] afinidad: el resto de hilos del proceso en {} CPU sets ({}){}", c.ligeros.size(),
                  ok ? "aceptado" : "RECHAZADO", ok ? "" : fmt::format(", error {}", GetLastError()));
    }
  });
  const BOOL ok = SetThreadSelectedCpuSets(GetCurrentThread(), c.pesados.data(), ULONG(c.pesados.size()));
  std::string ids;
  for (unsigned long id : c.pesados) ids += fmt::format(" {}", id);
  REXLOG_INFO("[carga] afinidad (modo {}): hilo {} en los CPU sets{} ({}{})", modo, quien, ids,
              ok ? "aceptado" : "RECHAZADO", ok ? "" : fmt::format(", error {}", GetLastError()));
#else
  (void)quien;
#endif
}

}  // namespace nfsmw::carga
