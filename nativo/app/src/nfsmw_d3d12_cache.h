#pragma once

/*
 * Disk caches of the Direct3D 12 backend of the native renderer (docs/motor-nativo-d3d12.md, phase 5).
 *
 *   - CacheDxil: compiled shaders. DXIL does not depend on the GPU or the driver, so a file filled on the PC can
 *     be copied to the console. The key is computed from the final HLSL text and the compiler settings
 *     (ClaveDxil), so a change in the converter or in the variants gives new keys by itself: stale records are
 *     just never read again.
 *   - CachePipelines: an ID3D12PipelineLibrary. Its blob belongs to that GPU and driver: if it is from another,
 *     the library starts empty and the file is replaced on the next save.
 *
 * Both files go to CarpetaCache(): cache_root if set, otherwise <user_data_root>/cache (in UWP, LocalState: the
 * package folder is read-only), otherwise cache/ next to the executable. Ring thread only.
 */

#include <rex/ui/d3d12/d3d12_api.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace nfsmw::d3d12 {

std::filesystem::path CarpetaCache();

// Key of a DXIL shader: the HLSL text and everything else that changes the result (profile, -D, flags).
uint64_t ClaveDxil(std::string_view fuente, std::string_view ajustes);
// True if the DXIL container carries the validator's signature (its 16-byte digest is not all zeros). DXC only
// signs when it can load dxil.dll; a driver refuses unsigned DXIL when creating the pipeline.
bool DxilFirmado(const std::vector<uint8_t>& dxil);
// XXH3 of some bytes, to build pipeline names (CachePipelines::Crear) from stable data.
uint64_t Huella(const void* datos, size_t bytes, uint64_t semilla = 0);

class CacheDxil {
 public:
  ~CacheDxil();
  // Reads the whole file (every record stays in memory) and opens it for appending. Without a usable file the
  // cache only works in memory.
  void Iniciar();
  // The stored DXIL, or null.
  const std::vector<uint8_t>* Buscar(uint64_t clave) const;
  // Stores and appends to the file (flushed at once, so a killed process loses nothing).
  void Guardar(uint64_t clave, const std::vector<uint8_t>& dxil);
  size_t registros() const { return registros_.size(); }
  size_t aciertos() const { return aciertos_; }

 private:
  static constexpr uint64_t kMaxBytes = uint64_t(64) << 20;
  std::filesystem::path ruta_;
  std::FILE* escritura_ = nullptr;
  uint64_t tamano_ = 0;
  std::unordered_map<uint64_t, std::vector<uint8_t>> registros_;
  mutable size_t aciertos_ = 0;
};

class CachePipelines {
 public:
  // Without ID3D12Device1 or an ID3D12PipelineLibrary, Crear just creates the pipeline. With
  // `permitir_biblioteca` false no library is even asked for (Xbox One: CreatePipelineLibrary removes the
  // device with DRIVER_INTERNAL_ERROR).
  void Iniciar(ID3D12Device* dispositivo, bool permitir_biblioteca = true);
  // The pipeline from the library if it holds `nombre` with the same description; otherwise created (and
  // stored). `nombre` has to identify the whole description, root signature included: the caller builds it
  // from stable data (no pointers) and kVersion. Null if it cannot be created.
  Microsoft::WRL::ComPtr<ID3D12PipelineState> Crear(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc, uint64_t nombre,
                                                    HRESULT* error = nullptr);
  // Writes the library if it has new pipelines and none was added in the last `quieto` (so as not to write
  // during a burst of compilations). Zero: now.
  void GuardarSiHaceFalta(std::chrono::milliseconds quieto);
  size_t cargados() const { return cargados_; }
  size_t creados() const { return creados_; }

  // Bump when the root signatures or anything else outside the names changes.
  static constexpr uint64_t kVersion = 1;

 private:
  ID3D12Device* dispositivo_ = nullptr;
  Microsoft::WRL::ComPtr<ID3D12PipelineLibrary> biblioteca_;
  std::vector<uint8_t> blob_;  // the library reads it for as long as it lives
  std::filesystem::path ruta_;
  bool sucia_ = false;
  std::chrono::steady_clock::time_point ultimo_cambio_;
  size_t cargados_ = 0;
  size_t creados_ = 0;
};

}  // namespace nfsmw::d3d12
