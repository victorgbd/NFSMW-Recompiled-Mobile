#pragma once

/*
 * Direct3D 12 backend of the native renderer (docs/motor-nativo-d3d12.md in NFSMW-Recompiled).
 *
 * The ring thread records into its own command lists and submits them to the provider's direct queue, the same
 * one the presenter paints on: the presenter signals its fence after RefreshGuestOutput returns, so whatever this
 * thread submitted before that runs first, with no extra synchronization.
 *
 * Several command allocators in a ring: one is reused only after the GPU has finished the submission that last
 * used it (D3D12SubmissionTracker). Everything else that a submission uses follows the same rule:
 *   - the shader-visible descriptors: one segment of the ring heap per allocator (Descriptores);
 *   - the upload buffers (Subir);
 *   - resources dropped while the GPU may still read them (Diferir).
 * RTV and DSV descriptors are read when the command is recorded, so they are plain CPU slots (ReservarRtv/Dsv).
 *
 * Everything here belongs to the ring thread: created, used and destroyed there.
 */

#include "nfsmw_d3d12_cache.h"
#include "nfsmw_d3d12_shaders.h"

#include <rex/ui/d3d12/d3d12_api.h>
#include <rex/ui/d3d12/d3d12_provider.h>
#include <rex/ui/d3d12/d3d12_submission_tracker.h>
#include <rex/ui/d3d12/d3d12_upload_buffer_pool.h>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nfsmw::d3d12 {

// Non-shader-visible slots of one descriptor type (RTV or DSV), in heaps of 256 that are never freed.
class MontonCpu {
 public:
  void Iniciar(ID3D12Device* dispositivo, D3D12_DESCRIPTOR_HEAP_TYPE tipo, uint32_t tamano_descriptor) {
    dispositivo_ = dispositivo;
    tipo_ = tipo;
    tamano_ = tamano_descriptor;
  }
  // {0} if no heap could be created.
  D3D12_CPU_DESCRIPTOR_HANDLE Reservar();
  void Liberar(D3D12_CPU_DESCRIPTOR_HANDLE descriptor) {
    if (descriptor.ptr) libres_.push_back(descriptor);
  }

 private:
  static constexpr uint32_t kPorMonton = 256;
  ID3D12Device* dispositivo_ = nullptr;
  D3D12_DESCRIPTOR_HEAP_TYPE tipo_ = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  uint32_t tamano_ = 0;
  std::vector<Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>> montones_;
  uint32_t usados_en_ultimo_ = kPorMonton;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> libres_;
};

class ContextoD3D12 {
 public:
  // Shader-visible view descriptors available to one submission.
  static constexpr uint32_t kDescriptoresPorEnvio = 32768;
  // Shader-visible samplers (the D3D12 limit for one heap), created once and never freed.
  static constexpr uint32_t kMuestreadores = 2048;
  // Upload pool page: larger requests get a buffer of their own (Subir).
  static constexpr size_t kPaginaSubidas = size_t(16) << 20;

  // Null if a D3D12 object cannot be created (the reason goes to the log).
  static std::unique_ptr<ContextoD3D12> Crear(rex::ui::d3d12::D3D12Provider& provider);
  ~ContextoD3D12();

  // Opens the command list on the next allocator, waiting for the GPU if it is still using it (and then frees
  // what that submission held). The view heap is already bound.
  ID3D12GraphicsCommandList* Abrir();
  // The open list, or null.
  ID3D12GraphicsCommandList* Lista() const { return abierta_ ? lista_.Get() : nullptr; }
  // Closes and submits the open list. False if it fails (the list is closed anyway).
  bool Enviar();
  // Called at the start of every Enviar, before the list is closed: the draws use it to finish the vertex copies
  // their workers still have pending into upload memory the list reads (nfsmw_nativo_d3d12_copias_hilos).
  void AntesDeEnviar(std::function<void()> f) { antes_de_enviar_ = std::move(f); }
  // Submits what is recorded and opens the next list (all command list state is lost: heaps are bound again).
  ID3D12GraphicsCommandList* Renovar() {
    Enviar();
    return Abrir();
  }
  // Waits until the GPU has finished everything submitted (before destroying what it uses).
  void EsperarTodo();

  // Index of the submission being recorded, and the last one the GPU has finished.
  uint64_t EnvioActual() const { return seguimiento_.GetCurrentSubmission(); }
  uint64_t EnvioCompletado() const { return seguimiento_.GetCompletedSubmission(); }

  // `n` consecutive shader-visible view descriptors for the open submission. False if its segment is full.
  bool Descriptores(uint32_t n, D3D12_CPU_DESCRIPTOR_HANDLE& cpu, D3D12_GPU_DESCRIPTOR_HANDLE& gpu);
  // Upload memory valid until the open submission finishes. Null if it cannot be had.
  uint8_t* Subir(size_t tamano, size_t alineacion, D3D12_GPU_VIRTUAL_ADDRESS& gpu, ID3D12Resource** bufer = nullptr,
                 size_t* desplazamiento = nullptr);
  // Keeps the resource alive until the GPU has finished the open submission.
  void Diferir(Microsoft::WRL::ComPtr<ID3D12Resource> recurso);

  MontonCpu& Rtv() { return rtv_; }
  MontonCpu& Dsv() { return dsv_; }
  // Shader resource views in CPU-only heaps: copied to the visible ring (Descriptores) when a draw uses them.
  MontonCpu& Srv() { return srv_; }
  // Index in the visible sampler heap of a sampler with that description (created the first time). 0 (the first
  // one created) if the heap is full.
  uint32_t Muestreador(const D3D12_SAMPLER_DESC& desc);
  D3D12_GPU_DESCRIPTOR_HANDLE TablaMuestreadores() const {
    return muestreadores_->GetGPUDescriptorHandleForHeapStart();
  }

  // HLSL to DXIL with the provider's dxcompiler.dll (`perfil` such as L"cs_6_0"), through the DXIL cache. Empty on
  // failure, with the compiler's messages in the log under `nombre`.
  std::vector<uint8_t> Compilar(std::string_view fuente, const wchar_t* perfil, const char* nombre);
  // A root signature from its description; null (logged) on failure.
  Microsoft::WRL::ComPtr<ID3D12RootSignature> CrearFirma(const D3D12_ROOT_SIGNATURE_DESC& desc, const char* nombre);

  // The test color in `salida` (the presenter's D3D12GuestOutputRefreshContext::resource_uav_capable, in
  // kGuestOutputInternalState, left in that state): a blue that brightens with `swap`, and a white band across
  // the top eighth. Row 0 of a D3D12 texture is the top of the image: if the band shows at the bottom of the
  // screen, the orientation is wrong.
  bool PintarPrueba(ID3D12Resource* salida, uint64_t swap);

  // The disk caches (nfsmw_d3d12_cache.h), opened in Crear. The pipeline library is saved by whoever presents
  // (GuardarSiHaceFalta) and when the context is destroyed.
  CacheDxil& Dxil() { return cache_dxil_; }
  CachePipelines& Pipelines() { return cache_pipelines_; }

  rex::ui::d3d12::D3D12Provider& provider() const { return provider_; }
  ID3D12Device* dispositivo() const { return provider_.GetDevice(); }
  // Shaders as DXBC for shader model 5.1 (FXC) instead of DXIL: the driver does not reach shader model 6.0 (Xbox
  // One in UWP), or nfsmw_d3d12_dxbc forces it. Every compiler of the backend follows it.
  bool dxbc() const { return dxbc_; }

 private:
  static constexpr uint32_t kAsignadores = 3;

  explicit ContextoD3D12(rex::ui::d3d12::D3D12Provider& provider)
      : provider_(provider), subidas_(provider, kPaginaSubidas) {}
  // Slot of the open submission (same index as its allocator).
  uint32_t Ranura() const { return uint32_t(seguimiento_.GetCurrentSubmission() % kAsignadores); }
  void LiberarCompletados();
  // GPU time of the submission that last used this slot (already finished), for the marker (nfsmw_carga.h).
  void LeerMarcas(uint32_t ranura);
  std::vector<uint8_t> CompilarConDxc(std::string_view fuente, const wchar_t* perfil, const char* nombre);
  // With d3d12_debug: the debug layer's warnings and errors go to the log (the first kMensajesMaximos).
  void RevisarDepuracion();
  static constexpr uint32_t kMensajesMaximos = 200;

  rex::ui::d3d12::D3D12Provider& provider_;
  rex::ui::d3d12::D3D12SubmissionTracker seguimiento_;
  std::array<Microsoft::WRL::ComPtr<ID3D12CommandAllocator>, kAsignadores> asignadores_;
  Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> lista_;
  bool abierta_ = false;
  std::function<void()> antes_de_enviar_;
  // Ring of shader-visible view descriptors: kDescriptoresPorEnvio per allocator.
  Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> vistas_;
  uint32_t vistas_usadas_ = 0;
  bool vistas_llenas_avisado_ = false;
  // ClearUnorderedAccessViewFloat also needs the UAV in a CPU-only heap (PintarPrueba).
  Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> uav_cpu_;
  MontonCpu rtv_;
  MontonCpu dsv_;
  MontonCpu srv_;
  Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> muestreadores_;
  std::unordered_map<uint64_t, uint32_t> indices_muestreadores_;
  uint32_t muestreadores_usados_ = 0;
  bool muestreadores_llenos_avisado_ = false;
  rex::ui::d3d12::D3D12UploadBufferPool subidas_;
  std::deque<std::pair<uint64_t, Microsoft::WRL::ComPtr<ID3D12Resource>>> diferidos_;
  // DXC or FXC (dxbc_), loaded on first use.
  bool dxbc_ = false;
  CompiladorDxil compilador_;
  bool compilador_listo_ = false;
  bool compilador_fallido_ = false;
  CacheDxil cache_dxil_;
  CachePipelines cache_pipelines_;
  // Timestamps at the start and end of each submission: two per allocator, resolved to a readback buffer.
  Microsoft::WRL::ComPtr<ID3D12QueryHeap> marcas_;
  Microsoft::WRL::ComPtr<ID3D12Resource> lectura_marcas_;
  double ns_por_marca_ = 0.0;
  std::array<bool, kAsignadores> ranura_marcada_{};
  uint64_t fin_marca_previa_ = 0;  // end of the last submission read: overlaps are counted once
  Microsoft::WRL::ComPtr<ID3D12InfoQueue> cola_depuracion_;
  uint32_t mensajes_registrados_ = 0;
};

}  // namespace nfsmw::d3d12
