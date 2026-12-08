// nfsmw - native renderer, part C2 on Direct3D 12: render targets, copies (resolve and clear) and presentation
// of the game's image (docs/motor-nativo-d3d12.md in NFSMW-Recompiled).
//
// The same DestinosNativos as the Vulkan one (nfsmw_nativo_destinos.cpp), following the OpenGL ES port
// (nfsmw_nativo_destinos_gles.cpp): what is needed to be exact and none of the Vulkan optimizations yet.
// Everything runs on the ring thread and records into its command list (nfsmw_d3d12_contexto.h).

#pragma once

#include "nfsmw_nativo_destinos.h"

#include <rex/ui/d3d12/d3d12_api.h>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace rex::memory {
class Memory;
}
namespace nfsmw::d3d12 {
class ContextoD3D12;
}

namespace nfsmw::nativo {

// A render target or a resolved texture. Color: R8G8B8A8_UNORM, render target and shader resource. Depth:
// R24G8_TYPELESS, depth-stencil view D24_UNORM_S8_UINT and shader resource R24_UNORM_X8_TYPELESS.
struct ImagenD3D12 {
  Microsoft::WRL::ComPtr<ID3D12Resource> recurso;
  // State of the whole resource after the last recorded barrier.
  D3D12_RESOURCE_STATES estado = D3D12_RESOURCE_STATE_COMMON;
  // RTV (color) or DSV (depth), in a CPU heap of the context.
  D3D12_CPU_DESCRIPTOR_HANDLE vista = {};
  uint32_t ancho = 0;
  uint32_t alto = 0;
  bool profundidad = false;
  // It has contents: cleared on first use, like Preparar in Vulkan.
  bool preparada = false;
  // copy_dest_swap of the copy that wrote it (red and blue swapped).
  bool intercambio_rb = false;
  // Shader resource views the draws made of it, by swizzle (ContextoD3D12::Srv; freed with the image).
  mutable std::vector<std::pair<uint32_t, D3D12_CPU_DESCRIPTOR_HANDLE>> vistas_lectura;
};

// nullptr, with the cause in the log, if it could not be set up. Created, used and destroyed on the ring thread.
std::unique_ptr<DestinosNativos> CrearDestinosD3D12(nfsmw::d3d12::ContextoD3D12* contexto,
                                                    rex::memory::Memory* memoria);

}  // namespace nfsmw::nativo
