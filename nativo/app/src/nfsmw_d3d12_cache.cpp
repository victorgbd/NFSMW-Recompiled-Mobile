#include "nfsmw_d3d12_cache.h"

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#include <cstring>
#include <string>

// See nfsmw_shader_library.cpp: xxHash with memcpy reads.
#undef XXH_FORCE_MEMORY_ACCESS
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

REXCVAR_DECLARE(std::string, cache_root);
REXCVAR_DECLARE(std::string, user_data_root);

REXCVAR_DEFINE_BOOL(nfsmw_d3d12_biblioteca_pipelines, true, "UI/D3D12",
                    "D3D12: guardar los pipelines en una ID3D12PipelineLibrary (cache/nfsmw_d3d12_pipelines.bin) "
                    "para no crearlos en cada arranque. En la Xbox One se apaga sola: su driver pierde la GPU al "
                    "crearla");

namespace nfsmw::d3d12 {

namespace {

constexpr const wchar_t* kFicheroDxil = L"nfsmw_d3d12_dxil.bin";
constexpr const wchar_t* kFicheroPipelines = L"nfsmw_d3d12_pipelines.bin";
// Read-only seed of the DXIL cache next to the executable (tools/empaquetar_uwp.ps1 puts it in the package).
constexpr const wchar_t* kFicheroSemilla = L"nfsmw_d3d12_semilla.bin";
// Header of the DXIL file: "ND3X", version, then records {uint64 key, uint32 bytes, DXIL}.
constexpr uint32_t kMagiaDxil = 0x58334E44u;  // "ND3X" in little-endian
constexpr uint32_t kVersionDxil = 2;  // 2: the Xbox may have saved unsigned DXIL with 1

std::FILE* Abrir(const std::filesystem::path& ruta, const wchar_t* modo) {
  return _wfopen(ruta.c_str(), modo);
}

}  // namespace

std::filesystem::path CarpetaCache() {
  if (const std::string& raiz = REXCVAR_GET(cache_root); !raiz.empty()) {
    return rex::to_path(raiz);
  }
  if (const std::string& datos = REXCVAR_GET(user_data_root); !datos.empty()) {
    return rex::to_path(datos) / "cache";
  }
  return rex::filesystem::GetExecutableFolder() / "cache";
}

uint64_t ClaveDxil(std::string_view fuente, std::string_view ajustes) {
  XXH3_state_t estado;
  XXH3_64bits_reset(&estado);
  XXH3_64bits_update(&estado, ajustes.data(), ajustes.size());
  const uint8_t separador = 0;
  XXH3_64bits_update(&estado, &separador, 1);
  XXH3_64bits_update(&estado, fuente.data(), fuente.size());
  return XXH3_64bits_digest(&estado);
}

uint64_t Huella(const void* datos, size_t bytes, uint64_t semilla) {
  return XXH3_64bits_withSeed(datos, bytes, semilla);
}

// --- CacheDxil ---------------------------------------------------------------------------------------------------

CacheDxil::~CacheDxil() {
  if (escritura_) std::fclose(escritura_);
}

// Reads the records of a cache file into `registros` (an existing key keeps its value). Bytes of whole records
// read, header included; 0 if the file is missing or not of this version.
static uint64_t LeerRegistros(const std::filesystem::path& ruta,
                              std::unordered_map<uint64_t, std::vector<uint8_t>>& registros) {
  uint64_t validos = 0;
  std::FILE* f = Abrir(ruta, L"rb");
  if (!f) {
    return 0;
  }
  uint32_t cabecera[2] = {};
  if (std::fread(cabecera, sizeof(cabecera), 1, f) == 1 && cabecera[0] == kMagiaDxil && cabecera[1] == kVersionDxil) {
    validos = sizeof(cabecera);
    for (;;) {
      uint64_t clave = 0;
      uint32_t bytes = 0;
      if (std::fread(&clave, sizeof(clave), 1, f) != 1 || std::fread(&bytes, sizeof(bytes), 1, f) != 1 ||
          bytes == 0 || bytes > (uint32_t(16) << 20)) {
        break;
      }
      std::vector<uint8_t> dxil(bytes);
      if (std::fread(dxil.data(), 1, bytes, f) != bytes) {
        break;
      }
      registros.emplace(clave, std::move(dxil));
      validos += sizeof(clave) + sizeof(bytes) + bytes;
    }
  }
  std::fclose(f);
  return validos;
}

void CacheDxil::Iniciar() {
  ruta_ = CarpetaCache() / kFicheroDxil;
  std::error_code error;
  std::filesystem::create_directories(ruta_.parent_path(), error);
  const uint64_t validos = LeerRegistros(ruta_, registros_);
  const uint64_t en_disco = std::filesystem::file_size(ruta_, error);
  if (validos == 0) {
    escritura_ = Abrir(ruta_, L"wb");
    if (escritura_) {
      const uint32_t cabecera[2] = {kMagiaDxil, kVersionDxil};
      std::fwrite(cabecera, sizeof(cabecera), 1, escritura_);
      std::fflush(escritura_);
      tamano_ = sizeof(cabecera);
    }
  } else {
    if (!error && validos < en_disco) {
      // A record cut short at the end (the process died while writing): cut the file where the last whole one ends.
      std::filesystem::resize_file(ruta_, validos, error);
    }
    escritura_ = Abrir(ruta_, L"ab");
    tamano_ = validos;
  }
  if (!escritura_) {
    REXLOG_WARN("[nativo] D3D12: no se puede escribir la cache de shaders {}: solo en memoria",
                rex::path_to_utf8(ruta_));
  }
  REXLOG_INFO("[nativo] D3D12: cache de shaders {} con {} shaders ({} KB)", rex::path_to_utf8(ruta_),
              registros_.size(), tamano_ >> 10);
  // The seed next to the executable (in the UWP package): shaders compiled on the PC, so that the console does
  // not have to compile them with FXC on its slow cores. Read only, never written; the keys carry the format and
  // the HLSL text, so a record that does not match this build is just never asked for.
  const std::filesystem::path semilla = rex::filesystem::GetExecutableFolder() / kFicheroSemilla;
  const size_t antes = registros_.size();
  if (LeerRegistros(semilla, registros_)) {
    REXLOG_INFO("[nativo] D3D12: semilla de shaders {}: {} shaders nuevos", rex::path_to_utf8(semilla),
                registros_.size() - antes);
  }
}

bool DxilFirmado(const std::vector<uint8_t>& dxil) {
  if (dxil.size() < 20 || std::memcmp(dxil.data(), "DXBC", 4) != 0) {
    return false;
  }
  for (size_t i = 4; i < 20; ++i) {
    if (dxil[i]) {
      return true;
    }
  }
  return false;
}

const std::vector<uint8_t>* CacheDxil::Buscar(uint64_t clave) const {
  const auto it = registros_.find(clave);
  if (it == registros_.end()) {
    return nullptr;
  }
  ++aciertos_;
  return &it->second;
}

void CacheDxil::Guardar(uint64_t clave, const std::vector<uint8_t>& dxil) {
  if (dxil.empty()) {
    return;
  }
  // Unsigned (dxil.dll did not load): the driver will refuse it, and it must not stay in the file.
  if (!DxilFirmado(dxil)) {
    static bool avisado = false;
    if (!avisado) {
      avisado = true;
      REXLOG_ERROR("[nativo] D3D12: DXC da DXIL sin firmar (no cargo dxil.dll): el driver rechazara los pipelines");
    }
    return;
  }
  if (!registros_.emplace(clave, dxil).second) {
    return;
  }
  if (!escritura_ || tamano_ + dxil.size() > kMaxBytes) {
    return;
  }
  const uint32_t bytes = uint32_t(dxil.size());
  std::fwrite(&clave, sizeof(clave), 1, escritura_);
  std::fwrite(&bytes, sizeof(bytes), 1, escritura_);
  std::fwrite(dxil.data(), 1, bytes, escritura_);
  std::fflush(escritura_);
  tamano_ += sizeof(clave) + sizeof(bytes) + bytes;
}

// --- CachePipelines ----------------------------------------------------------------------------------------------

void CachePipelines::Iniciar(ID3D12Device* dispositivo, bool permitir_biblioteca) {
  dispositivo_ = dispositivo;
  if (!permitir_biblioteca || !REXCVAR_GET(nfsmw_d3d12_biblioteca_pipelines)) {
    REXLOG_INFO("[nativo] D3D12: sin ID3D12PipelineLibrary ({}): los pipelines se crean siempre",
                permitir_biblioteca ? "nfsmw_d3d12_biblioteca_pipelines = false" : "Xbox One");
    return;
  }
  // Ask before creating one: a driver without support may not just fail the call.
  D3D12_FEATURE_DATA_SHADER_CACHE soporte = {};
  if (FAILED(dispositivo->CheckFeatureSupport(D3D12_FEATURE_SHADER_CACHE, &soporte, sizeof(soporte))) ||
      !(soporte.SupportFlags & D3D12_SHADER_CACHE_SUPPORT_LIBRARY)) {
    REXLOG_INFO("[nativo] D3D12: el driver no anuncia ID3D12PipelineLibrary (flags {:#x}): los pipelines se crean "
                "siempre",
                uint32_t(soporte.SupportFlags));
    return;
  }
  Microsoft::WRL::ComPtr<ID3D12Device1> dispositivo1;
  if (FAILED(dispositivo->QueryInterface(IID_PPV_ARGS(&dispositivo1)))) {
    REXLOG_INFO("[nativo] D3D12: sin ID3D12Device1: los pipelines se crean siempre");
    return;
  }
  ruta_ = CarpetaCache() / kFicheroPipelines;
  std::error_code error;
  std::filesystem::create_directories(ruta_.parent_path(), error);
  if (std::FILE* f = Abrir(ruta_, L"rb")) {
    std::fseek(f, 0, SEEK_END);
    const long tamano = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (tamano > 0) {
      blob_.resize(size_t(tamano));
      if (std::fread(blob_.data(), 1, blob_.size(), f) != blob_.size()) {
        blob_.clear();
      }
    }
    std::fclose(f);
  }
  HRESULT hr = E_FAIL;
  if (!blob_.empty()) {
    hr = dispositivo1->CreatePipelineLibrary(blob_.data(), blob_.size(), IID_PPV_ARGS(&biblioteca_));
    if (FAILED(hr)) {
      REXLOG_INFO("[nativo] D3D12: la cache de pipelines es de otra GPU o de otro driver ({:#x}): se empieza de cero",
                  uint32_t(hr));
      blob_.clear();
      biblioteca_.Reset();
    }
  }
  if (!biblioteca_) {
    hr = dispositivo1->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&biblioteca_));
    if (FAILED(hr)) {
      REXLOG_INFO("[nativo] D3D12: el driver no da ID3D12PipelineLibrary ({:#x}): los pipelines se crean siempre",
                  uint32_t(hr));
      biblioteca_.Reset();
      return;
    }
  }
  REXLOG_INFO("[nativo] D3D12: cache de pipelines {} ({} KB)", rex::path_to_utf8(ruta_),
              blob_.size() >> 10);
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> CachePipelines::Crear(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
                                                                  uint64_t nombre, HRESULT* error) {
  Microsoft::WRL::ComPtr<ID3D12PipelineState> pso;
  wchar_t texto[24];
  if (biblioteca_) {
    std::swprintf(texto, std::size(texto), L"%016llx", static_cast<unsigned long long>(nombre ^ kVersion));
    if (SUCCEEDED(biblioteca_->LoadGraphicsPipeline(texto, &desc, IID_PPV_ARGS(&pso)))) {
      ++cargados_;
      if (error) *error = S_OK;
      return pso;
    }
  }
  const HRESULT hr = dispositivo_->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
  if (error) *error = hr;
  if (FAILED(hr)) {
    return nullptr;
  }
  ++creados_;
  // Fails if the name is already there with another description (a stale record): it is just not stored.
  if (biblioteca_ && SUCCEEDED(biblioteca_->StorePipeline(texto, pso.Get()))) {
    sucia_ = true;
    ultimo_cambio_ = std::chrono::steady_clock::now();
  }
  return pso;
}

void CachePipelines::GuardarSiHaceFalta(std::chrono::milliseconds quieto) {
  if (!sucia_ || !biblioteca_ || std::chrono::steady_clock::now() - ultimo_cambio_ < quieto) {
    return;
  }
  sucia_ = false;
  const auto antes = std::chrono::steady_clock::now();
  std::vector<uint8_t> datos(biblioteca_->GetSerializedSize());
  if (datos.empty() || FAILED(biblioteca_->Serialize(datos.data(), datos.size()))) {
    REXLOG_WARN("[nativo] D3D12: la biblioteca de pipelines no se serializa");
    return;
  }
  // To a temporary file and then over the old one: a cut write never leaves a half library.
  std::filesystem::path temporal = ruta_;
  temporal += L".tmp";
  std::FILE* f = Abrir(temporal, L"wb");
  const bool escrito = f && std::fwrite(datos.data(), 1, datos.size(), f) == datos.size();
  if (f) std::fclose(f);
  std::error_code error;
  if (escrito) {
    std::filesystem::rename(temporal, ruta_, error);
  }
  if (!escrito || error) {
    REXLOG_WARN("[nativo] D3D12: no se pudo escribir la cache de pipelines {}", rex::path_to_utf8(ruta_));
    std::filesystem::remove(temporal, error);
    return;
  }
  const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - antes).count();
  REXLOG_INFO("[nativo] D3D12: cache de pipelines guardada ({} KB, {} creados y {} cargados en esta sesion, {:.1f} ms)",
              datos.size() >> 10, creados_, cargados_, ms);
}

}  // namespace nfsmw::d3d12
