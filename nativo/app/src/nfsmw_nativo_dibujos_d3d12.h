// nfsmw - native renderer, parts C3-C6 on Direct3D 12: the ring's draws with the Vulkan shader library converted
// to HLSL and DXIL (docs/motor-nativo-d3d12.md in NFSMW-Recompiled).
//
// The same job as DibujosGles (nfsmw_nativo_dibujos_gles.cpp), from which it is ported: vertices, indices, textures
// and constants from guest memory, the programs from the library's SPIR-V (nfsmw_d3d12_shaders.cpp) and the Xenos
// fixed-function state translated with the same tables, into pipeline state objects. What GLES does to be exact is
// here; of its optimizations, only those that cost nothing (vertex deduplication, early Z, invisible and
// vegetation draw pruning). Everything runs on the ring thread and records into ContextoD3D12's command list.

#pragma once

#include "nfsmw_nativo_destinos_d3d12.h"
#include "nfsmw_nativo_dibujos.h"

#include <rex/ui/d3d12/d3d12_api.h>

#include <cstdint>
#include <memory>

namespace rex::memory {
class Memory;
}
namespace nfsmw::d3d12 {
class ContextoD3D12;
}

namespace nfsmw::nativo {

// What the D3D12 C2 provides to the draws (the D3D12 counterpart of ContextoDestinosGles).
class ContextoDestinosD3D12 {
 public:
  virtual ~ContextoDestinosD3D12() = default;
  // Render targets, cleared on first use. nullptr on failure.
  virtual ImagenD3D12* DestinoColor(uint32_t base, uint32_t formato, uint32_t pitch) = 0;
  virtual ImagenD3D12* DestinoProfundidad(uint32_t base, uint32_t formato, uint32_t pitch) = 0;
  // Texture resolved by C2 at that physical address, or nullptr.
  virtual ImagenD3D12* TexturaResuelta(uint32_t direccion) = 0;
  // Records the barrier that leaves the image in that state (C2 keeps track of every image's state).
  virtual void Transicion(ImagenD3D12& imagen, D3D12_RESOURCE_STATES estado) = 0;
};

class DibujosD3D12 {
 public:
  // nullptr if it could not be set up (the reason is logged). On the ring thread.
  static std::unique_ptr<DibujosD3D12> Crear(nfsmw::d3d12::ContextoD3D12* contexto, rex::memory::Memory* memoria,
                                             ContextoDestinosD3D12* destinos);
  virtual ~DibujosD3D12() = default;

  virtual bool Dibujar(const PeticionDibujo& peticion) = 0;
  // C2 has recorded its own pipelines, root signatures or render targets: the next draw sets everything again.
  virtual void EstadoPerdido() = 0;
  // At every Swap: frame boundary of the texture checks and eviction.
  virtual void FinDeFotograma() = 0;
  virtual EstadisticasDibujos Estadisticas() const = 0;
  // Every vertex copy the workers still have pending, done (nfsmw_nativo_d3d12_copias_hilos). Before the read
  // pointer goes back to the game: from then on it may rewrite those vertices.
  virtual void EsperarCopias() = 0;
};

}  // namespace nfsmw::nativo
