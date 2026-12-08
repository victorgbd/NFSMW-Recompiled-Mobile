#pragma once

// CPU AND GPU LOAD, for the marker (nfsmw_marcador_fps.h)
//
// CPU: the time the system has charged to the process and to each of its threads, between two samples, against
// the wall time. On Windows/UWP with Toolhelp + GetThreadTimes, on Linux/Android from /proc/self/task. The
// scheduler counts in ticks (15.6 ms on Windows), so over half a second a thread is off by a few percent.
//   - the process: percent of all the cores it can use (on the Xbox One, the 6 the game gets);
//   - each thread: percent of one core. A thread at ~100 % holds the frame back even with the total at 30 %:
//     that is the number to watch on the Jaguar.
//
// GPU: what the native renderer submits, timestamped at the start and end of each submission by the backend
// (D3D12: ContextoD3D12; Vulkan: the work slots of nfsmw_nativo_destinos.cpp). Overlaps are counted once. Not
// included: the presenter's own pass (output, FSR, ImGui) and the cutscene videos. GLES does not measure it.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nfsmw::carga {

// From the backend, when it reads back a submission's timestamps: GPU time it was busy, in ns.
void SumarGpu(uint64_t ns);

struct Hilo {
  std::string nombre;  // the thread's description, or its id if it has none
  float porcentaje;    // of one core
};

struct Muestra {
  bool cpu_valida = false;
  float cpu_total = 0.0f;  // of all cores, 0-100
  float nucleos_usados = 0.0f;
  uint32_t nucleos = 0;
  std::vector<Hilo> hilos;  // the busiest, most loaded first

  bool gpu_valida = false;  // some backend is measuring
  float gpu = 0.0f;         // percent of the wall time the GPU was busy with our work
  double gpu_ns = 0.0;      // busy ns in the interval (for ms per frame)
  double intervalo_ns = 0.0;
};

// Each one keeps its own previous sample: the marker and the periodic log measure independently.
class Medidor {
 public:
  Medidor();
  ~Medidor();
  // Since the previous call (the first returns nothing valid). From one thread at a time.
  Muestra Medir(size_t hilos_maximos);

 private:
  struct Estado;
  std::unique_ptr<Estado> e_;
};

// Names the calling thread for the thread lists (Windows/UWP; elsewhere it does nothing). ASCII only.
void NombrarHiloActual(const char* nombre);

// Puts the calling thread with the other threads that set the frame pace (nfsmw_afinidad_hilos, Windows/UWP;
// elsewhere and with the cvar at 0 it does nothing). Once per thread, from the thread itself.
void HiloPesado(const char* quien);

// Periodic log of the load (nfsmw_log_carga_s): starts its thread if the cvar asks for it. Once, at startup.
void IniciarRegistro();

}  // namespace nfsmw::carga
