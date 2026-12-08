#include "nfsmw_d3d12_contexto.h"

#include "nfsmw_carga.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ui/d3d12/d3d12_presenter.h>

#include <algorithm>
#include <cstring>

#if REX_PLATFORM_UWP
#include <winrt/Windows.System.Profile.h>
#endif

// See nfsmw_shader_library.cpp: xxHash with memcpy reads.
#undef XXH_FORCE_MEMORY_ACCESS
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

REXCVAR_DEFINE_BOOL(nfsmw_d3d12_dxbc, false, "UI/D3D12",
                    "D3D12: compilar los shaders a DXBC (FXC, shader model 5.1) aunque el driver admita DXIL. Sin "
                    "esto se usa DXBC solo si el driver no llega al shader model 6.0 (Xbox One)")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace nfsmw::d3d12 {

namespace {

// Any Xbox (One, One S, One X, Series S, Series X): the UWP app's device family, which does not depend on the GPU.
bool EsXbox() {
#if REX_PLATFORM_UWP
  try {
    return winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() == L"Windows.Xbox";
  } catch (...) {
    return false;
  }
#else
  return false;
#endif
}

}  // namespace

// --- MontonCpu ---------------------------------------------------------------------------------------------------

D3D12_CPU_DESCRIPTOR_HANDLE MontonCpu::Reservar() {
  if (!libres_.empty()) {
    const D3D12_CPU_DESCRIPTOR_HANDLE descriptor = libres_.back();
    libres_.pop_back();
    return descriptor;
  }
  if (usados_en_ultimo_ >= kPorMonton) {
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    desc.Type = tipo_;
    desc.NumDescriptors = kPorMonton;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> monton;
    if (!dispositivo_ || FAILED(dispositivo_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&monton)))) {
      REXLOG_ERROR("[nativo] D3D12: no se pudo crear un monton de descriptores RTV/DSV");
      return {};
    }
    montones_.push_back(std::move(monton));
    usados_en_ultimo_ = 0;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE descriptor = montones_.back()->GetCPUDescriptorHandleForHeapStart();
  descriptor.ptr += SIZE_T(usados_en_ultimo_++) * tamano_;
  return descriptor;
}

// --- ContextoD3D12 -----------------------------------------------------------------------------------------------

std::unique_ptr<ContextoD3D12> ContextoD3D12::Crear(rex::ui::d3d12::D3D12Provider& provider) {
  std::unique_ptr<ContextoD3D12> contexto(new ContextoD3D12(provider));
  ID3D12Device* dispositivo = provider.GetDevice();
  // Already lost before the ring thread does anything (seen on the Xbox): say why and since when.
  provider.ReportDeviceRemoved("arranque del hilo del anillo");
  // Every Xbox takes the path that was tried on the Xbox One, whatever its GPU says: the One X and the Series
  // X|S have other GPUs, and what each driver does with a pipeline library or with DXIL is not known. The
  // GPU's id also counts (the One's, 0x1414:0xD000), and both go to the log for a console not seen yet.
  const bool familia_xbox = EsXbox();
  bool gpu_xbox_one = false;
  {
    Microsoft::WRL::ComPtr<IDXGIFactory4> fabrica;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> adaptador;
    DXGI_ADAPTER_DESC1 desc = {};
    if (provider.GetDXGIFactory() && SUCCEEDED(provider.GetDXGIFactory()->QueryInterface(IID_PPV_ARGS(&fabrica))) &&
        SUCCEEDED(fabrica->EnumAdapterByLuid(dispositivo->GetAdapterLuid(), IID_PPV_ARGS(&adaptador))) &&
        SUCCEEDED(adaptador->GetDesc1(&desc))) {
      gpu_xbox_one = desc.VendorId == 0x1414 && desc.DeviceId == 0xD000;
      REXLOG_INFO("[nativo] D3D12: adaptador {:04X}:{:04X}, {} MB de memoria de video{}", desc.VendorId,
                  desc.DeviceId, desc.DedicatedVideoMemory / (1024 * 1024),
                  familia_xbox ? ", familia Windows.Xbox" : "");
    }
  }
  const bool xbox = familia_xbox || gpu_xbox_one;
  {
    D3D12_FEATURE_DATA_SHADER_MODEL modelo = {D3D_SHADER_MODEL_6_0};
    const bool dxil = SUCCEEDED(dispositivo->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &modelo,
                                                                 sizeof(modelo))) &&
                      modelo.HighestShaderModel >= D3D_SHADER_MODEL_6_0;
    // On an Xbox always DXBC: the One gives no shader model 6, the shader seed in the package is DXBC, and
    // DXIL in a UWP package (signed by dxil.dll) has not run on any console.
    contexto->dxbc_ = !dxil || xbox || REXCVAR_GET(nfsmw_d3d12_dxbc);
    REXLOG_INFO("[nativo] D3D12: shaders en {}",
                !contexto->dxbc_ ? "DXIL (DXC, shader model 6.0)"
                : !dxil          ? "DXBC (FXC, shader model 5.1: el driver no da DXIL)"
                : xbox           ? "DXBC (FXC, shader model 5.1: Xbox)"
                                 : "DXBC (FXC, shader model 5.1; nfsmw_d3d12_dxbc)");
  }
  contexto->cache_dxil_.Iniciar();
  // Xbox One (SraKmd, 0x1414:0xD000): CreatePipelineLibrary(nullptr, 0) removed the device with
  // DRIVER_INTERNAL_ERROR, outside every command list (DRED), so the library is not asked for on any Xbox.
  contexto->cache_pipelines_.Iniciar(dispositivo, !xbox);
  if (!contexto->seguimiento_.Initialize(dispositivo, provider.GetDirectQueue())) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear la fence del hilo del anillo");
    return nullptr;
  }
  for (auto& asignador : contexto->asignadores_) {
    if (FAILED(dispositivo->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&asignador)))) {
      REXLOG_ERROR("[nativo] D3D12: no se pudo crear un command allocator");
      return nullptr;
    }
  }
  // Created closed: Abrir resets it on the allocator of the moment.
  if (FAILED(dispositivo->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, contexto->asignadores_[0].Get(),
                                            nullptr, IID_PPV_ARGS(&contexto->lista_))) ||
      FAILED(contexto->lista_->Close())) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear la command list del hilo del anillo");
    return nullptr;
  }
  contexto->lista_->SetName(L"nfsmw anillo");
  D3D12_DESCRIPTOR_HEAP_DESC monton = {};
  monton.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  monton.NumDescriptors = kDescriptoresPorEnvio * kAsignadores;
  monton.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dispositivo->CreateDescriptorHeap(&monton, IID_PPV_ARGS(&contexto->vistas_)))) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear el monton de descriptores visible ({} descriptores)",
                 monton.NumDescriptors);
    return nullptr;
  }
  D3D12_DESCRIPTOR_HEAP_DESC muestreadores = {};
  muestreadores.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
  muestreadores.NumDescriptors = kMuestreadores;
  muestreadores.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  if (FAILED(dispositivo->CreateDescriptorHeap(&muestreadores, IID_PPV_ARGS(&contexto->muestreadores_)))) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear el monton de samplers");
    return nullptr;
  }
  monton.NumDescriptors = 1;
  monton.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
  if (FAILED(dispositivo->CreateDescriptorHeap(&monton, IID_PPV_ARGS(&contexto->uav_cpu_)))) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear el monton de descriptores de CPU");
    return nullptr;
  }
  // Only exists with the debug layer (d3d12_debug).
  if (SUCCEEDED(dispositivo->QueryInterface(IID_PPV_ARGS(&contexto->cola_depuracion_)))) {
    REXLOG_INFO("[nativo] D3D12: capa de depuracion activa, sus avisos y errores van al registro");
  }
  // GPU time for the marker. Without it everything else works the same.
  {
    UINT64 frecuencia = 0;
    D3D12_QUERY_HEAP_DESC consultas = {};
    consultas.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    consultas.Count = kAsignadores * 2;
    D3D12_HEAP_PROPERTIES lectura = {};
    lectura.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bufer = {};
    bufer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufer.Width = sizeof(uint64_t) * kAsignadores * 2;
    bufer.Height = 1;
    bufer.DepthOrArraySize = 1;
    bufer.MipLevels = 1;
    bufer.SampleDesc.Count = 1;
    bufer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (SUCCEEDED(provider.GetDirectQueue()->GetTimestampFrequency(&frecuencia)) && frecuencia &&
        SUCCEEDED(dispositivo->CreateQueryHeap(&consultas, IID_PPV_ARGS(&contexto->marcas_))) &&
        SUCCEEDED(dispositivo->CreateCommittedResource(&lectura, D3D12_HEAP_FLAG_NONE, &bufer,
                                                       D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                       IID_PPV_ARGS(&contexto->lectura_marcas_)))) {
      contexto->ns_por_marca_ = 1e9 / double(frecuencia);
    } else {
      contexto->marcas_.Reset();
      REXLOG_WARN("[nativo] D3D12: sin marcas de tiempo de la GPU (el marcador no mostrara su uso)");
    }
  }
  contexto->rtv_.Iniciar(dispositivo, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, provider.GetRTVDescriptorSize());
  contexto->dsv_.Iniciar(dispositivo, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, provider.GetDSVDescriptorSize());
  contexto->srv_.Iniciar(dispositivo, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, provider.GetViewDescriptorSize());
  return contexto;
}

ContextoD3D12::~ContextoD3D12() {
  if (abierta_) {
    lista_->Close();
    abierta_ = false;
  }
  EsperarTodo();  // the allocators, the heaps and the deferred resources may still be in use by the GPU
  cache_pipelines_.GuardarSiHaceFalta(std::chrono::milliseconds(0));
}

void ContextoD3D12::EsperarTodo() {
  seguimiento_.AwaitAllSubmissionsCompletion();
  LiberarCompletados();
}

void ContextoD3D12::LeerMarcas(uint32_t ranura) {
  // Abrir has just waited for the submission that last used this slot, so its timestamps are resolved.
  // Slots are read in submission order.
  if (!marcas_ || !ranura_marcada_[ranura]) {
    return;
  }
  ranura_marcada_[ranura] = false;
  const D3D12_RANGE rango = {sizeof(uint64_t) * 2 * ranura, sizeof(uint64_t) * 2 * (ranura + 1)};
  void* mapa = nullptr;
  if (FAILED(lectura_marcas_->Map(0, &rango, &mapa))) {
    return;
  }
  uint64_t marcas[2];
  std::memcpy(marcas, static_cast<const uint8_t*>(mapa) + rango.Begin, sizeof(marcas));
  const D3D12_RANGE nada = {0, 0};
  lectura_marcas_->Unmap(0, &nada);
  const uint64_t inicio = std::max(marcas[0], fin_marca_previa_);
  if (marcas[1] > inicio && marcas[1] - inicio < uint64_t(1e9 / ns_por_marca_)) {  // less than a second
    nfsmw::carga::SumarGpu(uint64_t(double(marcas[1] - inicio) * ns_por_marca_));
  }
  fin_marca_previa_ = std::max(fin_marca_previa_, marcas[1]);
}

void ContextoD3D12::LiberarCompletados() {
  const uint64_t completado = seguimiento_.GetCompletedSubmission();
  while (!diferidos_.empty() && diferidos_.front().first <= completado) {
    diferidos_.pop_front();
  }
  subidas_.Reclaim(completado);
}

ID3D12GraphicsCommandList* ContextoD3D12::Abrir() {
  if (abierta_) {
    return lista_.Get();
  }
  const uint64_t actual = seguimiento_.GetCurrentSubmission();
  if (actual > kAsignadores) {
    seguimiento_.AwaitSubmissionCompletion(actual - kAsignadores);
  }
  LiberarCompletados();
  LeerMarcas(Ranura());
  ID3D12CommandAllocator* asignador = asignadores_[Ranura()].Get();
  if (FAILED(asignador->Reset()) || FAILED(lista_->Reset(asignador, nullptr))) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo abrir la command list");
    return nullptr;
  }
  abierta_ = true;
  vistas_usadas_ = 0;
  ID3D12DescriptorHeap* montones[] = {vistas_.Get(), muestreadores_.Get()};
  lista_->SetDescriptorHeaps(2, montones);
  if (marcas_) {
    lista_->EndQuery(marcas_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, Ranura() * 2);
  }
  return lista_.Get();
}

bool ContextoD3D12::Enviar() {
  if (antes_de_enviar_) {
    antes_de_enviar_();
  }
  if (!abierta_) {
    return true;
  }
  abierta_ = false;
  if (marcas_) {
    const uint32_t ranura = Ranura();
    lista_->EndQuery(marcas_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, ranura * 2 + 1);
    lista_->ResolveQueryData(marcas_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, ranura * 2, 2, lectura_marcas_.Get(),
                             sizeof(uint64_t) * 2 * ranura);
    ranura_marcada_[ranura] = true;
  }
  if (FAILED(lista_->Close())) {
    REXLOG_ERROR("[nativo] D3D12: la command list no se pudo cerrar");
    return false;
  }
  ID3D12CommandList* listas[] = {lista_.Get()};
  provider_.GetDirectQueue()->ExecuteCommandLists(1, listas);
  seguimiento_.NextSubmission();
  RevisarDepuracion();
  return true;
}

void ContextoD3D12::RevisarDepuracion() {
  if (!cola_depuracion_) {
    return;
  }
  const UINT64 n = cola_depuracion_->GetNumStoredMessages();
  for (UINT64 i = 0; i < n && mensajes_registrados_ < kMensajesMaximos; ++i) {
    SIZE_T tamano = 0;
    cola_depuracion_->GetMessage(i, nullptr, &tamano);
    std::vector<uint8_t> memoria(tamano);
    auto* mensaje = reinterpret_cast<D3D12_MESSAGE*>(memoria.data());
    if (FAILED(cola_depuracion_->GetMessage(i, mensaje, &tamano))) {
      continue;
    }
    if (mensaje->Severity > D3D12_MESSAGE_SEVERITY_WARNING) {
      continue;  // info and messages
    }
    ++mensajes_registrados_;
    REXLOG_WARN("[nativo] D3D12 depuracion ({}): {}",
                mensaje->Severity == D3D12_MESSAGE_SEVERITY_WARNING ? "aviso" : "ERROR",
                std::string_view(mensaje->pDescription, mensaje->DescriptionByteLength ? mensaje->DescriptionByteLength - 1 : 0));
    if (mensajes_registrados_ == kMensajesMaximos) {
      REXLOG_WARN("[nativo] D3D12 depuracion: {} mensajes registrados, no se registran mas", kMensajesMaximos);
    }
  }
  cola_depuracion_->ClearStoredMessages();
}

bool ContextoD3D12::Descriptores(uint32_t n, D3D12_CPU_DESCRIPTOR_HANDLE& cpu, D3D12_GPU_DESCRIPTOR_HANDLE& gpu) {
  if (!abierta_ || vistas_usadas_ + n > kDescriptoresPorEnvio) {
    if (abierta_ && !vistas_llenas_avisado_) {
      vistas_llenas_avisado_ = true;
      REXLOG_ERROR("[nativo] D3D12: se acabaron los {} descriptores de un envio", kDescriptoresPorEnvio);
    }
    return false;
  }
  const uint32_t indice = Ranura() * kDescriptoresPorEnvio + vistas_usadas_;
  vistas_usadas_ += n;
  cpu = provider_.OffsetViewDescriptor(vistas_->GetCPUDescriptorHandleForHeapStart(), indice);
  gpu = provider_.OffsetViewDescriptor(vistas_->GetGPUDescriptorHandleForHeapStart(), indice);
  return true;
}

uint8_t* ContextoD3D12::Subir(size_t tamano, size_t alineacion, D3D12_GPU_VIRTUAL_ADDRESS& gpu, ID3D12Resource** bufer,
                              size_t* desplazamiento) {
  ID3D12Resource* recurso = nullptr;
  size_t offset = 0;
  if (tamano + alineacion > kPaginaSubidas) {
    // Larger than a page of the pool: an upload buffer of its own, kept until this submission is done.
    D3D12_HEAP_PROPERTIES monton = {};
    monton.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = tamano;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> propio;
    void* mapa = nullptr;
    if (FAILED(dispositivo()->CreateCommittedResource(&monton, D3D12_HEAP_FLAG_NONE, &desc,
                                                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                      IID_PPV_ARGS(&propio))) ||
        FAILED(propio->Map(0, nullptr, &mapa))) {
      REXLOG_ERROR("[nativo] D3D12: no se pudo crear un bufer de subida de {} MB", tamano >> 20);
      return nullptr;
    }
    gpu = propio->GetGPUVirtualAddress();
    if (bufer) *bufer = propio.Get();
    if (desplazamiento) *desplazamiento = 0;
    Diferir(std::move(propio));  // unmapped when released
    return static_cast<uint8_t*>(mapa);
  }
  uint8_t* datos = subidas_.Request(seguimiento_.GetCurrentSubmission(), tamano, alineacion, &recurso, &offset, &gpu);
  if (bufer) *bufer = recurso;
  if (desplazamiento) *desplazamiento = offset;
  return datos;
}

void ContextoD3D12::Diferir(Microsoft::WRL::ComPtr<ID3D12Resource> recurso) {
  if (recurso) {
    diferidos_.emplace_back(seguimiento_.GetCurrentSubmission(), std::move(recurso));
  }
}

std::vector<uint8_t> ContextoD3D12::Compilar(std::string_view fuente, const wchar_t* perfil, const char* nombre) {
  // The settings of the key: the profile, the format and the arguments of CompiladorDxil::CompilarEtapa (change
  // the "v" when they change).
  std::string ajustes = dxbc_ ? "contexto v2 dxbc " : "contexto v2 ";
  for (const wchar_t* c = perfil; *c; ++c) ajustes.push_back(char(*c));
  const uint64_t clave = ClaveDxil(fuente, ajustes);
  if (const std::vector<uint8_t>* guardado = cache_dxil_.Buscar(clave)) {
    return *guardado;
  }
  std::vector<uint8_t> dxil = CompilarConDxc(fuente, perfil, nombre);
  cache_dxil_.Guardar(clave, dxil);
  return dxil;
}

std::vector<uint8_t> ContextoD3D12::CompilarConDxc(std::string_view fuente, const wchar_t* perfil,
                                                   const char* nombre) {
  if (!compilador_listo_) {
    if (compilador_fallido_) {
      return {};
    }
    if (!(dxbc_ ? compilador_.IniciarFxc() : compilador_.Iniciar())) {
      compilador_fallido_ = true;
      REXLOG_ERROR("[nativo] D3D12: no se pueden compilar shaders: {}", compilador_.error());
      return {};
    }
    compilador_listo_ = true;
  }
  // The stage from the profile's first letter (L"cs_6_0", L"vs_6_0", L"ps_6_0"); the model follows dxbc_.
  std::vector<uint8_t> objeto = compilador_.CompilarEtapa(fuente, char(perfil[0]), nullptr);
  if (objeto.empty()) {
    REXLOG_ERROR("[nativo] D3D12: {} no compila ({}): {}", nombre, dxbc_ ? "FXC" : "DXC", compilador_.error());
  }
  return objeto;
}

Microsoft::WRL::ComPtr<ID3D12RootSignature> ContextoD3D12::CrearFirma(const D3D12_ROOT_SIGNATURE_DESC& desc,
                                                                     const char* nombre) {
  Microsoft::WRL::ComPtr<ID3DBlob> serializada, error;
  if (FAILED(provider_.SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serializada, &error))) {
    REXLOG_ERROR("[nativo] D3D12: la firma raiz {} no se serializa: {}", nombre,
                 error ? static_cast<const char*>(error->GetBufferPointer()) : "(sin mensaje)");
    return nullptr;
  }
  Microsoft::WRL::ComPtr<ID3D12RootSignature> firma;
  if (FAILED(dispositivo()->CreateRootSignature(0, serializada->GetBufferPointer(), serializada->GetBufferSize(),
                                                IID_PPV_ARGS(&firma)))) {
    REXLOG_ERROR("[nativo] D3D12: no se pudo crear la firma raiz {}", nombre);
    return nullptr;
  }
  return firma;
}

uint32_t ContextoD3D12::Muestreador(const D3D12_SAMPLER_DESC& desc) {
  const uint64_t clave = XXH3_64bits(&desc, sizeof(desc));
  if (const auto it = indices_muestreadores_.find(clave); it != indices_muestreadores_.end()) {
    return it->second;
  }
  if (muestreadores_usados_ >= kMuestreadores) {
    if (!muestreadores_llenos_avisado_) {
      muestreadores_llenos_avisado_ = true;
      REXLOG_ERROR("[nativo] D3D12: los {} samplers distintos ya estan creados: los nuevos usan el primero",
                   kMuestreadores);
    }
    return 0;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE cpu = muestreadores_->GetCPUDescriptorHandleForHeapStart();
  cpu.ptr += SIZE_T(muestreadores_usados_) * provider_.GetSamplerDescriptorSize();
  dispositivo()->CreateSampler(&desc, cpu);
  indices_muestreadores_.emplace(clave, muestreadores_usados_);
  return muestreadores_usados_++;
}

bool ContextoD3D12::PintarPrueba(ID3D12Resource* salida, uint64_t swap) {
  if (!salida) {
    return false;
  }
  ID3D12GraphicsCommandList* lista = Abrir();
  D3D12_CPU_DESCRIPTOR_HANDLE visible_cpu;
  D3D12_GPU_DESCRIPTOR_HANDLE visible_gpu;
  if (!lista || !Descriptores(1, visible_cpu, visible_gpu)) {
    return false;
  }
  ID3D12Device* dispositivo = provider_.GetDevice();
  D3D12_UNORDERED_ACCESS_VIEW_DESC vista = {};
  vista.Format = rex::ui::d3d12::D3D12Presenter::kGuestOutputFormat;
  vista.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
  const D3D12_CPU_DESCRIPTOR_HANDLE cpu = uav_cpu_->GetCPUDescriptorHandleForHeapStart();
  dispositivo->CreateUnorderedAccessView(salida, nullptr, &vista, cpu);
  dispositivo->CreateUnorderedAccessView(salida, nullptr, &vista, visible_cpu);

  D3D12_RESOURCE_BARRIER barrera = {};
  barrera.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrera.Transition.pResource = salida;
  barrera.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  barrera.Transition.StateBefore = rex::ui::d3d12::D3D12Presenter::kGuestOutputInternalState;
  barrera.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  lista->ResourceBarrier(1, &barrera);

  const float fase = float(swap % 240) / 239.0f;
  const float fondo[4] = {0.05f, 0.10f + 0.40f * fase, 0.35f, 1.0f};
  lista->ClearUnorderedAccessViewFloat(visible_gpu, cpu, salida, fondo, 0, nullptr);
  // The band is written after the background: both clears write the same texels.
  D3D12_RESOURCE_BARRIER uav = {};
  uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
  uav.UAV.pResource = salida;
  lista->ResourceBarrier(1, &uav);
  const D3D12_RESOURCE_DESC desc = salida->GetDesc();
  const D3D12_RECT franja = {0, 0, LONG(desc.Width), LONG(desc.Height / 8)};
  const float blanco[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  lista->ClearUnorderedAccessViewFloat(visible_gpu, cpu, salida, blanco, 1, &franja);

  barrera.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  barrera.Transition.StateAfter = rex::ui::d3d12::D3D12Presenter::kGuestOutputInternalState;
  lista->ResourceBarrier(1, &barrera);
  return Enviar();
}

}  // namespace nfsmw::d3d12
