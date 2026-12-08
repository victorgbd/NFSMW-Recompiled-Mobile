// nfsmw - native renderer, part C2 on Direct3D 12 (see the header).
//
// How it maps to the OpenGL ES version (nfsmw_nativo_destinos_gles.cpp), which follows the Vulkan one:
//   - A render target is a committed resource per (base, format, pitch), as tall as in Vulkan; a resolved texture
//     is another one per destination address. Each one remembers its state, and every use records the barrier
//     it needs (Transicion).
//   - The copy is CopyTextureRegion, or a linear draw when the scene is larger than the texture (the blit cases).
//   - A depth copy is a draw that writes SV_Depth: CopyTextureRegion only copies whole depth subresources.
//   - Clears are ClearRenderTargetView / ClearDepthStencilView on the whole image, as in GLES.
//   - Rows keep the D3D orientation: texture row 0 is the top of the image, which is also how D3D12 numbers
//     rows, so nothing is flipped anywhere.
//   - Small resolved textures (exposure) are copied to a readback buffer and written to guest memory when the
//     GPU has finished that submission (EscribirLecturas), without waiting.
//   - The presenter's output only allows UAV access: the output pass (game gamma ramp, post-processing, FXAA) is
//     a compute shader, the same code as the GLES one.
//   - Released resources wait until the GPU has finished the submission that used them (ContextoD3D12::Diferir).

#include "nfsmw_nativo_destinos_d3d12.h"

#include "nfsmw_ajustes_graficos.h"
#include "nfsmw_d3d12_contexto.h"
#include "nfsmw_nativo_copias_comun.h"
#include "nfsmw_nativo_dibujos_d3d12.h"
#include "nfsmw_reflejo_demanda.h"

#include <rex/cvar.h>
#include <rex/graphics/xenos.h>
#include <rex/logging.h>
#include <rex/system/xmemory.h>
#include <rex/ui/d3d12/d3d12_presenter.h>
#include <rex/ui/presenter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

REXCVAR_DECLARE(bool, nfsmw_nativo_diag_borrado);
REXCVAR_DECLARE(bool, nfsmw_nativo_rampa_gamma);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_leer_resueltas_texels);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_lecturas_cada);

namespace nfsmw::nativo {
namespace {

namespace xenos = rex::graphics::xenos;
using Microsoft::WRL::ComPtr;
using rex::ui::d3d12::D3D12Presenter;

constexpr uint32_t kAltoMaximoDestino = 2048;
constexpr DXGI_FORMAT kFormatoColor = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT kFormatoProfundidad = DXGI_FORMAT_R24G8_TYPELESS;
constexpr DXGI_FORMAT kVistaProfundidad = DXGI_FORMAT_D24_UNORM_S8_UINT;
constexpr DXGI_FORMAT kLecturaProfundidad = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
// Read state for shaders of any stage (the output pass is compute, the copies are pixel shaders).
constexpr D3D12_RESOURCE_STATES kEstadoLectura = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;

struct ResueltaD3D12 {
  ImagenD3D12 imagen;
  uint32_t formato_guest = 0;
  bool intercambio_rb = false;
};

// A read-back in flight: its buffer, the submission that fills it and where it goes in the guest.
struct LecturaD3D12 {
  ComPtr<ID3D12Resource> bufer;
  uint64_t capacidad = 0;
  uint64_t envio = 0;
  uint32_t paso_fila = 0;  // bytes per row in the buffer (multiple of 256)
  uint32_t base = 0;       // RB_COPY_DEST_BASE
  int32_t x0 = 0;
  int32_t y0 = 0;
  uint32_t ancho = 0;
  uint32_t alto = 0;
  uint32_t pitch = 0;
  uint32_t alto_destino = 0;
  uint32_t info = 0;  // RB_COPY_DEST_INFO
};

// --- Shaders --------------------------------------------------------------------------------------------------

// The output pass: nfsmw_salida_rampa_gamma.frag (the GLES kPixelesSalida) as a compute shader, because the
// presenter's output texture only allows UAV access.
constexpr const char* kSalida = R"(
Texture2D<float4> origen : register(t0);
RWTexture2D<float4> salida : register(u0);
SamplerState lineal : register(s0);
cbuffer Rampa : register(b0) {
  float4 entradas[256];
  float4 mezcla;   // saturacion, vibracion, 1 / gamma
  float4 efectos;  // vineta, lineas
};
cbuffer Parametros : register(b1) {
  uint exacta;
  uint graduacion;
  uint fxaa;
  uint relleno;
  int2 desplazamiento;
  float2 inverso;
  uint2 tamano;
};
static const float3 kPesosLuma = float3(0.299, 0.587, 0.114);
float Luma(float2 uv) {
  return dot(origen.SampleLevel(lineal, uv, 0.0).rgb, kPesosLuma);
}
// FXAA at normal quality, like the SDK's (edge threshold 0.166, minimum 0.0833 and an 8-texel reach).
float3 Fxaa(float2 uv) {
  uint w, h;
  origen.GetDimensions(w, h);
  float2 paso = 1.0 / float2(w, h);
  float3 rgb_centro = origen.SampleLevel(lineal, uv, 0.0).rgb;
  float luma_centro = dot(rgb_centro, kPesosLuma);
  float luma_no = Luma(uv + float2(-paso.x, -paso.y));
  float luma_ne = Luma(uv + float2(paso.x, -paso.y));
  float luma_so = Luma(uv + float2(-paso.x, paso.y));
  float luma_se = Luma(uv + float2(paso.x, paso.y));
  float luma_min = min(luma_centro, min(min(luma_no, luma_ne), min(luma_so, luma_se)));
  float luma_max = max(luma_centro, max(max(luma_no, luma_ne), max(luma_so, luma_se)));
  if (luma_max - luma_min < max(0.0833, luma_max * 0.166)) {
    return rgb_centro;
  }
  float2 direccion = float2(-((luma_no + luma_ne) - (luma_so + luma_se)), (luma_no + luma_so) - (luma_ne + luma_se));
  float reduccion = max((luma_no + luma_ne + luma_so + luma_se) * (0.25 * 0.125), 1.0 / 128.0);
  float inversa_min = 1.0 / (min(abs(direccion.x), abs(direccion.y)) + reduccion);
  direccion = clamp(direccion * inversa_min, float2(-8.0, -8.0), float2(8.0, 8.0)) * paso;
  float3 rgb_a = 0.5 * (origen.SampleLevel(lineal, uv + direccion * (1.0 / 3.0 - 0.5), 0.0).rgb +
                        origen.SampleLevel(lineal, uv + direccion * (2.0 / 3.0 - 0.5), 0.0).rgb);
  float3 rgb_b = rgb_a * 0.5 + 0.25 * (origen.SampleLevel(lineal, uv + direccion * -0.5, 0.0).rgb +
                                       origen.SampleLevel(lineal, uv + direccion * 0.5, 0.0).rgb);
  float luma_b = dot(rgb_b, kPesosLuma);
  return (luma_b < luma_min || luma_b > luma_max) ? rgb_a : rgb_b;
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (id.x >= tamano.x || id.y >= tamano.y) {
    return;
  }
  int2 pixel = int2(id.xy) - desplazamiento;
  float2 uv = (float2(uint2(pixel)) + 0.5) * inverso;
  float3 texel;
  if (fxaa != 0) {
    texel = Fxaa(uv);
  } else if (exacta != 0) {
    texel = origen.Load(int3(pixel, 0)).rgb;
  } else {
    texel = origen.SampleLevel(lineal, uv, 0.0).rgb;
  }
  uint3 i = uint3(saturate(texel) * 255.0 + 0.5);
  float3 c = float3(entradas[i.r].r, entradas[i.g].g, entradas[i.b].b);
  if (graduacion != 0) {
    float luma = dot(max(c, 0.0), float3(0.2126, 0.7152, 0.0722));
    c = lerp(float3(luma, luma, luma), c, mezcla.x);
    float saturado = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = lerp(float3(luma, luma, luma), c, 1.0 + mezcla.y * (1.0 - saturate(saturado)));
    c = pow(max(c, float3(0.0001, 0.0001, 0.0001)), mezcla.zzz);
    float v = efectos.x;
    c *= (1.0 - v * max(0.0, 1.0 - uv.y / 0.42)) * (1.0 - v * max(0.0, 1.0 - (1.0 - uv.y) / 0.42)) *
         (1.0 - v * max(0.0, 1.0 - uv.x / 0.42)) * (1.0 - v * max(0.0, 1.0 - (1.0 - uv.x) / 0.42));
    if ((uint(pixel.y) % 3u) == 0u) {
      c *= 1.0 - efectos.y * 0.7;
    }
    c = saturate(c);
  }
  salida[id.xy] = float4(c, 1.0);
}
)";

// Full-viewport triangle for the copies: row 0 of the viewport at the top, and the texture coordinates of the
// source rectangle (rect = u0, v0, u1, v1) across it.
constexpr const char* kVerticesCopia = R"(
cbuffer Origen : register(b0) {
  float4 rect;
};
struct Salida {
  float4 posicion : SV_Position;
  float2 uv : TEXCOORD0;
};
Salida main(uint id : SV_VertexID) {
  float2 p = float2(float((id << 1) & 2), float(id & 2));
  Salida s;
  s.posicion = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
  s.uv = lerp(rect.xy, rect.zw, p);
  return s;
}
)";

constexpr const char* kPixelesEncoger = R"(
Texture2D<float4> origen : register(t0);
SamplerState lineal : register(s0);
float4 main(float4 posicion : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
  return origen.SampleLevel(lineal, uv, 0.0);
}
)";

// Depth copy: each destination pixel takes the source depth `delta` texels away.
constexpr const char* kVerticesProfundidad = R"(
float4 main(uint id : SV_VertexID) : SV_Position {
  float2 p = float2(float((id << 1) & 2), float(id & 2));
  return float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}
)";

constexpr const char* kPixelesProfundidad = R"(
cbuffer Delta : register(b0) {
  int2 delta;
};
Texture2D<float> origen : register(t0);
float main(float4 posicion : SV_Position) : SV_Depth {
  return origen.Load(int3(int2(posicion.xy) + delta, 0));
}
)";

class DestinosD3D12 final : public DestinosNativos, public ContextoDestinosD3D12 {
 public:
  DestinosD3D12(nfsmw::d3d12::ContextoD3D12* contexto, rex::memory::Memory* memoria)
      : contexto_(contexto), memoria_(memoria) {}

  ~DestinosD3D12() override {
    dibujos_.reset();
    // The GPU may still be using any of them: the context keeps them until then.
    for (auto& [clave, imagen] : destinos_) Destruir(imagen);
    for (auto& [clave, imagen] : profundidades_) Destruir(imagen);
    for (auto& [clave, resuelta] : resueltas_) Destruir(resuelta.imagen);
    for (LecturaD3D12& l : lecturas_pendientes_) contexto_->Diferir(std::move(l.bufer));
    for (LecturaD3D12& l : lecturas_libres_) contexto_->Diferir(std::move(l.bufer));
  }

  bool Inicializar() {
    ID3D12Device* dispositivo = contexto_->dispositivo();
    // Shared static sampler: linear, clamped.
    D3D12_STATIC_SAMPLER_DESC muestreador = {};
    muestreador.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    muestreador.AddressU = muestreador.AddressV = muestreador.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    muestreador.MaxLOD = D3D12_FLOAT32_MAX;
    muestreador.ShaderRegister = 0;

    // Output: b0 ramp (root CBV), b1 parameters (constants), table {t0 source, u0 output}, s0.
    {
      D3D12_DESCRIPTOR_RANGE rangos[2] = {};
      rangos[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      rangos[0].NumDescriptors = 1;
      rangos[0].OffsetInDescriptorsFromTableStart = 0;
      rangos[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      rangos[1].NumDescriptors = 1;
      rangos[1].OffsetInDescriptorsFromTableStart = 1;
      D3D12_ROOT_PARAMETER parametros[3] = {};
      parametros[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
      parametros[0].Descriptor.ShaderRegister = 0;
      parametros[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
      parametros[1].Constants.ShaderRegister = 1;
      parametros[1].Constants.Num32BitValues = kConstantesSalida;
      parametros[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
      parametros[2].DescriptorTable.NumDescriptorRanges = 2;
      parametros[2].DescriptorTable.pDescriptorRanges = rangos;
      muestreador.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      D3D12_ROOT_SIGNATURE_DESC desc = {};
      desc.NumParameters = 3;
      desc.pParameters = parametros;
      desc.NumStaticSamplers = 1;
      desc.pStaticSamplers = &muestreador;
      firma_salida_ = contexto_->CrearFirma(desc, "de la salida");
    }
    // Copies: b0 constants (4), table {t0}, s0 (pixel shader).
    {
      D3D12_DESCRIPTOR_RANGE rango = {};
      rango.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      rango.NumDescriptors = 1;
      D3D12_ROOT_PARAMETER parametros[2] = {};
      parametros[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
      parametros[0].Constants.ShaderRegister = 0;
      parametros[0].Constants.Num32BitValues = 4;
      parametros[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      parametros[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
      parametros[1].DescriptorTable.NumDescriptorRanges = 1;
      parametros[1].DescriptorTable.pDescriptorRanges = &rango;
      parametros[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
      muestreador.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
      D3D12_ROOT_SIGNATURE_DESC desc = {};
      desc.NumParameters = 2;
      desc.pParameters = parametros;
      desc.NumStaticSamplers = 1;
      desc.pStaticSamplers = &muestreador;
      firma_copias_ = contexto_->CrearFirma(desc, "de las copias");
    }
    if (!firma_salida_ || !firma_copias_) {
      return false;
    }

    const auto cs = contexto_->Compilar(kSalida, L"cs_6_0", "el shader de salida");
    const auto vs_copia = contexto_->Compilar(kVerticesCopia, L"vs_6_0", "el VS de las copias");
    const auto ps_encoger = contexto_->Compilar(kPixelesEncoger, L"ps_6_0", "el PS de encoger");
    const auto vs_profundidad = contexto_->Compilar(kVerticesProfundidad, L"vs_6_0", "el VS de profundidad");
    const auto ps_profundidad = contexto_->Compilar(kPixelesProfundidad, L"ps_6_0", "el PS de profundidad");
    if (cs.empty() || vs_copia.empty() || ps_encoger.empty() || vs_profundidad.empty() || ps_profundidad.empty()) {
      return false;
    }
    {
      D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
      desc.pRootSignature = firma_salida_.Get();
      desc.CS = {cs.data(), cs.size()};
      const HRESULT hr = dispositivo->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pso_salida_));
      if (FAILED(hr)) {
        REXLOG_ERROR("[nativo] C2 D3D12: no se pudo crear el pipeline de la salida ({:#010x}; DXIL de {} bytes, {})",
                     uint32_t(hr), cs.size(), d3d12::DxilFirmado(cs) ? "firmado" : "SIN FIRMAR");
        return false;
      }
    }
    {
      D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
      desc.pRootSignature = firma_copias_.Get();
      desc.VS = {vs_copia.data(), vs_copia.size()};
      desc.PS = {ps_encoger.data(), ps_encoger.size()};
      desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
      desc.SampleMask = UINT_MAX;
      desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
      desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
      desc.RasterizerState.DepthClipEnable = TRUE;
      desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
      desc.NumRenderTargets = 1;
      desc.RTVFormats[0] = kFormatoColor;
      desc.SampleDesc.Count = 1;
      // Names in the pipeline library: the shaders (the rest of each description is fixed in this code; change the
      // tag if it changes).
      auto nombre = [](const std::vector<uint8_t>& vs, const std::vector<uint8_t>& ps, uint64_t etiqueta) {
        return d3d12::Huella(vs.data(), vs.size(), d3d12::Huella(ps.data(), ps.size(), etiqueta));
      };
      pso_encoger_ = contexto_->Pipelines().Crear(desc, nombre(vs_copia, ps_encoger, 0xC0'1Aull));
      if (!pso_encoger_) {
        REXLOG_ERROR("[nativo] C2 D3D12: no se pudo crear el pipeline de encoger");
        return false;
      }
      desc.VS = {vs_profundidad.data(), vs_profundidad.size()};
      desc.PS = {ps_profundidad.data(), ps_profundidad.size()};
      desc.BlendState.RenderTarget[0].RenderTargetWriteMask = 0;
      desc.NumRenderTargets = 0;
      desc.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
      desc.DSVFormat = kVistaProfundidad;
      desc.DepthStencilState.DepthEnable = TRUE;
      desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
      desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
      pso_profundidad_ = contexto_->Pipelines().Crear(desc, nombre(vs_profundidad, ps_profundidad, 0xC0'2Dull));
      if (!pso_profundidad_) {
        REXLOG_ERROR("[nativo] C2 D3D12: no se pudo crear el pipeline de copia de profundidad");
        return false;
      }
    }
    rampa_gamma_ = REXCVAR_GET(nfsmw_nativo_rampa_gamma);
    for (uint32_t i = 0; i < 256; ++i) {
      for (uint32_t c = 0; c < 3; ++c) {
        rampa_juego_[i][c] = uint16_t((i << 2) | (i >> 6));  // identity until the game loads its ramp
      }
    }
    RecalcularRampa();
    dibujos_ = DibujosD3D12::Crear(contexto_, memoria_, this);
    if (!dibujos_) {
      REXLOG_ERROR("[nativo] C2 D3D12: los dibujos (C3-C6) no se pudieron preparar: solo copias y borrados");
    }
    REXLOG_INFO("[nativo] C2 D3D12: destinos de render, copias y salida sobre Direct3D 12; rampa de gamma {}; "
                "dibujos {}",
                rampa_gamma_ ? "SI" : "no", dibujos_ ? "SI" : "NO");
    return true;
  }

  // --- DestinosNativos -------------------------------------------------------------------------------------

  bool Copiar(const RegistrosCopia& reg) override {
    if (!contexto_->Abrir()) {
      return Rechazar(14, "no se pudo abrir la command list");
    }
    if (dibujos_) {
      dibujos_->EstadoPerdido();  // the copies set their own pipelines, root signatures and render targets
    }
    const uint32_t control = reg.rb_copy_control;
    const uint32_t origen = control & 0x7;
    const bool borrar_color = (control >> 8) & 0x1;
    const uint32_t comando = (control >> 20) & 0x3;
    const bool copiar =
        comando == uint32_t(xenos::CopyCommand::kRaw) || comando == uint32_t(xenos::CopyCommand::kConvert);
    const uint32_t pitch = reg.rb_surface_info & 0x3FFF;
    const uint32_t msaa = (reg.rb_surface_info >> 16) & 0x3;
    if (msaa != uint32_t(xenos::MsaaSamples::k1X) && avisados_.insert(1).second) {
      REXLOG_INFO("[nativo] C2 D3D12: destino con MSAA: se usa con 1 muestra");
    }
    if (origen >= xenos::kMaxColorRenderTargets) {
      // From depth: the copy goes to a resolved texture with the host depth format. With a depth source no
      // color is cleared (IsClearingColor, graphics/util/draw.h:534-538).
      const bool borrara = (control >> 9) & 0x1;
      if (copiar) {
        CopiarProfundidad(reg, pitch);
      }
      if (borrara) {
        BorrarProfundidad(reg, pitch);
      }
      return true;
    }
    const uint32_t info_color = reg.rb_color_info[origen];
    const uint32_t formato_color = (info_color >> 16) & 0xF;
    if (formato_color != uint32_t(xenos::ColorRenderTargetFormat::k_8_8_8_8) &&
        formato_color != uint32_t(xenos::ColorRenderTargetFormat::k_8_8_8_8_GAMMA)) {
      return Rechazar(100 + formato_color, "formato de destino de render todavia no soportado");
    }
    int32_t x0, y0, x1, y1;
    if (!Rectangulo(reg, pitch, x0, y0, x1, y1)) {
      return false;
    }
    ImagenD3D12* destino_render = ObtenerDestino(info_color & 0xFFF, formato_color, pitch);
    if (!destino_render) {
      return false;
    }
    Preparar(*destino_render);
    if (copiar) {
      const uint32_t info_destino = reg.rb_copy_dest_info;
      const uint32_t formato_destino = (info_destino >> 7) & 0x3F;
      if ((info_destino >> 3) & 0x1) {
        Rechazar(3, "copia a textura 3D o array: todavia no");
      } else if (formato_destino != uint32_t(xenos::ColorFormat::k_8_8_8_8) &&
                 formato_destino != uint32_t(xenos::ColorFormat::k_8_8_8_8_A) &&
                 formato_destino != uint32_t(xenos::ColorFormat::k_8_8_8_8_AS_16_16_16_16)) {
        Rechazar(200 + formato_destino, "formato de copia todavia no soportado");
      } else {
        CopiarColor(reg, *destino_render, x0, y0, x1, y1, info_destino, formato_destino);
      }
    }
    if (borrar_color) {
      std::array<float, 4> color{};
      if (REXCVAR_GET(nfsmw_nativo_diag_borrado)) {
        color = ColorDiagnosticoRgba(info_color & 0xFFF, formato_color, pitch);
      } else {
        const uint64_t valor = uint64_t(reg.rb_color_clear) | (uint64_t(reg.rb_color_clear_lo) << 32);
        for (uint32_t j = 0; j < 4; ++j) {
          color[j] = float((valor >> (j * 8)) & 0xFF) * (1.0f / 255.0f);
        }
      }
      BorrarColor(*destino_render, color.data());
      ++borrados_;
    }
    if ((control >> 9) & 0x1) {
      BorrarProfundidad(reg, pitch);
    }
    return true;
  }

  bool Presentar(rex::ui::Presenter* presentador, const TexturaSwap& swap, uint32_t ancho,
                 uint32_t alto) override {
    nfsmw::reflejo_demanda::AnotarSwap();  // nfsmw_reflejo_bajo_demanda
    EscribirLecturas();
    if (dibujos_) {
      dibujos_->EstadoPerdido();  // the output pass and the submissions below
      dibujos_->FinDeFotograma();
    }
    // The pipeline library once nothing new has been compiled for a few seconds (the process may be killed
    // without destroying the context: in UWP, on suspension).
    contexto_->Pipelines().GuardarSiHaceFalta(std::chrono::seconds(3));
    if (!presentador) {
      contexto_->Enviar();
      return false;
    }
    const uint32_t base = (swap.dword[1] & 0xFFFFF000) & 0x1FFFFFFF;
    auto it = resueltas_.find(base);
    if (it == resueltas_.end() || !it->second.imagen.preparada) {
      Rechazar(4, "Swap sin textura resuelta: se pinta el color de prueba");
      return false;  // the test color submits what is recorded
    }
    ResueltaD3D12& resuelta = it->second;
    const uint32_t w = std::min(ancho ? ancho : resuelta.imagen.ancho, resuelta.imagen.ancho);
    const uint32_t h = std::min(alto ? alto : resuelta.imagen.alto, resuelta.imagen.alto);
    // The display proportion: 16:9, or the front buffer's own when it is wider (nfsmw_proporcion_pantalla).
    const bool mas_ancha = uint64_t(w) * 9 > uint64_t(h) * 16 + h;
    bool pintado = false;
    presentador->RefreshGuestOutput(w, h, mas_ancha ? w : 1280, mas_ancha ? h : 720,
                                    [&](rex::ui::Presenter::GuestOutputRefreshContext& base_contexto) {
                                      auto& contexto =
                                          static_cast<D3D12Presenter::D3D12GuestOutputRefreshContext&>(base_contexto);
                                      pintado = PintarSalida(contexto.resource_uav_capable(), resuelta.imagen, w, h);
                                      if (pintado) {
                                        contexto.SetIs8bpc(true);
                                      }
                                      // Submitted inside the callback: the presenter's fence goes after it.
                                      contexto_->Enviar();
                                      return pintado;
                                    });
    contexto_->Enviar();  // if the presenter did not call back, the frame's copies still go out
    if (pintado) {
      ++presentados_;
    }
    return pintado;
  }

  void RampaGamma(const std::array<std::array<uint16_t, 3>, 256>& rampa) override {
    rampa_juego_ = rampa;
    RecalcularRampa();
  }

  // Occlusion queries count the draws' samples: phase 4. Until then the system's safe fallback.
  void EmpezarOclusion(uint32_t) override {}
  bool OclusionGpuPermitida() const override { return false; }
  bool TerminarOclusion(uint32_t, uint64_t& muestras) override {
    muestras = 0;
    return false;
  }
  void EstadisticasOclusion(uint64_t valores[5]) const override { std::fill(valores, valores + 5, 0); }

  // Parts C3-C6 (nfsmw_nativo_dibujos_d3d12.cpp).
  bool Dibujar(const PeticionDibujo& peticion) override {
    if (!dibujos_) {
      ++dibujos_rechazados_;
      return false;
    }
    return dibujos_->Dibujar(peticion);
  }
  EstadisticasDibujos EstadisticasDeDibujos() const override {
    if (dibujos_) {
      return dibujos_->Estadisticas();
    }
    EstadisticasDibujos e;
    e.rechazados = dibujos_rechazados_;
    return e;
  }

  // --- ContextoDestinosD3D12 (C3-C6) ------------------------------------------------------------------------

  ImagenD3D12* DestinoColor(uint32_t base, uint32_t formato, uint32_t pitch) override {
    ImagenD3D12* imagen = ObtenerDestino(base, formato, pitch);
    if (imagen) {
      Preparar(*imagen);
    }
    return imagen;
  }

  ImagenD3D12* DestinoProfundidad(uint32_t base, uint32_t formato, uint32_t pitch) override {
    ImagenD3D12* imagen = ObtenerProfundidad(base, formato, pitch);
    if (imagen) {
      Preparar(*imagen);
    }
    return imagen;
  }

  ImagenD3D12* TexturaResuelta(uint32_t direccion) override {
    const auto it = resueltas_.find(direccion);
    if (it == resueltas_.end() || !it->second.imagen.preparada) {
      return nullptr;
    }
    return &it->second.imagen;
  }

  void Transicion(ImagenD3D12& imagen, D3D12_RESOURCE_STATES estado) override {
    if (imagen.estado == estado) {
      return;
    }
    D3D12_RESOURCE_BARRIER barrera = {};
    barrera.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrera.Transition.pResource = imagen.recurso.Get();
    barrera.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrera.Transition.StateBefore = imagen.estado;
    barrera.Transition.StateAfter = estado;
    Lista()->ResourceBarrier(1, &barrera);
    imagen.estado = estado;
  }
  void EsperarSubidas() override {
    if (dibujos_) {
      dibujos_->EsperarCopias();
    }
  }

  uint64_t CopiasProfundidad() const override { return copias_profundidad_; }
  uint64_t BorradosProfundidad() const override { return borrados_profundidad_; }
  void Estadisticas(uint64_t& copias, uint64_t& borrados, uint64_t& presentados,
                    uint64_t& rechazos) const override {
    copias = copias_;
    borrados = borrados_;
    presentados = presentados_;
    rechazos = rechazos_;
  }
  void TiempoGpu(uint64_t& nanosegundos, uint64_t& trabajos) const override {
    nanosegundos = 0;
    trabajos = 0;
  }
  uint64_t MarcaGpuFinalNs() const override { return 0; }
  uint64_t TrabajosMarcasPrecisas() const override { return 0; }
  void EsperasGpu(uint64_t& veces, uint64_t& nanosegundos) const override {
    veces = 0;
    nanosegundos = 0;
  }
  void DuracionTrabajosGpu(uint64_t& veces, uint64_t& nanosegundos) const override {
    veces = 0;
    nanosegundos = 0;
  }
  void CosteGrabar(uint64_t coste[6]) const override { std::fill(coste, coste + 6, 0); }
  void TiempoGpuPorCategoria(std::array<uint64_t, kGpuCategorias>& nanosegundos) const override {
    nanosegundos.fill(0);
  }
  void EstadisticasPipeline(std::array<uint64_t, kGpuCategorias>& fragmentos,
                            std::array<uint64_t, kGpuCategorias>& vertices,
                            std::array<uint64_t, kGpuCategorias>& primitivas) const override {
    fragmentos.fill(0);
    vertices.fill(0);
    primitivas.fill(0);
  }
  void CopiasPorTamano(std::array<uint64_t, 4>& copias, std::array<uint64_t, 4>& pixeles) const override {
    copias.fill(0);
    pixeles.fill(0);
  }
  void EstadisticasPorShader(std::vector<uint64_t>& fragmentos, std::vector<uint64_t>& dibujos,
                             uint64_t& fotogramas) const override {
    fragmentos.clear();
    dibujos.clear();
    fotogramas = 0;
  }
  void IntervalosEntreSwaps(std::array<uint64_t, kCubetasSwap>& cubetas, uint64_t& solapes,
                            double& peor_ms) const override {
    cubetas.fill(0);
    solapes = 0;
    peor_ms = 0.0;
  }
  void CostePresentar(uint64_t coste[12]) const override { std::fill(coste, coste + 12, 0); }

 private:
  static constexpr uint32_t kConstantesSalida = 10;

  bool Rechazar(uint32_t causa, const char* texto) {
    ++rechazos_;
    if (avisados_.insert(causa).second) {
      REXLOG_WARN("[nativo] C2 D3D12: {} (causa {})", texto, causa);
    }
    return false;
  }

  bool Rectangulo(const RegistrosCopia& reg, uint32_t pitch, int32_t& x0, int32_t& y0, int32_t& x1, int32_t& y1) {
    uint32_t causa = 0;
    if (!RectanguloCopia(reg, pitch, memoria_, x0, y0, x1, y1, causa)) {
      return Rechazar(causa, causa == 5 ? "vertices de la copia en un formato no soportado" : "rectangulo de copia vacio");
    }
    return true;
  }

  ID3D12GraphicsCommandList* Lista() { return contexto_->Abrir(); }

  // --- Images ----------------------------------------------------------------------------------------------

  bool Crear(ImagenD3D12& imagen, uint32_t ancho, uint32_t alto, bool profundidad) {
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = ancho;
    desc.Height = alto;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = profundidad ? kFormatoProfundidad : kFormatoColor;
    desc.SampleDesc.Count = 1;
    desc.Flags = profundidad ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES monton = {};
    monton.Type = D3D12_HEAP_TYPE_DEFAULT;
    const D3D12_RESOURCE_STATES inicial =
        profundidad ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET;
    ID3D12Device* dispositivo = contexto_->dispositivo();
    ImagenD3D12 nueva;
    if (FAILED(dispositivo->CreateCommittedResource(&monton, contexto_->provider().GetHeapFlagCreateNotZeroed(),
                                                    &desc, inicial, nullptr, IID_PPV_ARGS(&nueva.recurso)))) {
      REXLOG_ERROR("[nativo] C2 D3D12: no se pudo crear una textura de {}x{} ({})", ancho, alto,
                   profundidad ? "profundidad" : "color");
      return false;
    }
    nueva.vista = profundidad ? contexto_->Dsv().Reservar() : contexto_->Rtv().Reservar();
    if (!nueva.vista.ptr) {
      return false;
    }
    if (profundidad) {
      D3D12_DEPTH_STENCIL_VIEW_DESC vista = {};
      vista.Format = kVistaProfundidad;
      vista.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
      dispositivo->CreateDepthStencilView(nueva.recurso.Get(), &vista, nueva.vista);
    } else {
      D3D12_RENDER_TARGET_VIEW_DESC vista = {};
      vista.Format = kFormatoColor;
      vista.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
      dispositivo->CreateRenderTargetView(nueva.recurso.Get(), &vista, nueva.vista);
    }
    nueva.estado = inicial;
    nueva.ancho = ancho;
    nueva.alto = alto;
    nueva.profundidad = profundidad;
    imagen = std::move(nueva);
    return true;
  }

  void Destruir(ImagenD3D12& imagen) {
    for (const auto& [swizzle, vista] : imagen.vistas_lectura) {
      contexto_->Srv().Liberar(vista);
    }
    if (imagen.vista.ptr) {
      (imagen.profundidad ? contexto_->Dsv() : contexto_->Rtv()).Liberar(imagen.vista);
    }
    contexto_->Diferir(std::move(imagen.recurso));
    imagen = ImagenD3D12{};
  }

  // A shader resource view of the image in the open submission's descriptors (table of `n` starting at it).
  bool VistaLectura(const ImagenD3D12& imagen, uint32_t n, D3D12_CPU_DESCRIPTOR_HANDLE& cpu,
                    D3D12_GPU_DESCRIPTOR_HANDLE& gpu) {
    if (!contexto_->Descriptores(n, cpu, gpu)) {
      return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC vista = {};
    vista.Format = imagen.profundidad ? kLecturaProfundidad : kFormatoColor;
    vista.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    vista.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    vista.Texture2D.MipLevels = 1;
    contexto_->dispositivo()->CreateShaderResourceView(imagen.recurso.Get(), &vista, cpu);
    return true;
  }

  void BorrarColor(ImagenD3D12& imagen, const float* color) {
    Transicion(imagen, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Lista()->ClearRenderTargetView(imagen.vista, color, 0, nullptr);
  }

  void BorrarProfundidadStencil(ImagenD3D12& imagen, float profundidad, uint8_t stencil) {
    Transicion(imagen, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    Lista()->ClearDepthStencilView(imagen.vista, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, profundidad,
                                   stencil, 0, nullptr);
  }

  // First use: cleared to zero (color) or to the far plane (depth), like Preparar in Vulkan.
  void Preparar(ImagenD3D12& imagen) {
    if (imagen.preparada) {
      return;
    }
    if (imagen.profundidad) {
      BorrarProfundidadStencil(imagen, 1.0f, 0);
    } else {
      const float cero[4] = {};
      BorrarColor(imagen, cero);
    }
    imagen.preparada = true;
  }

  ImagenD3D12* ObtenerDestino(uint32_t base, uint32_t formato, uint32_t pitch) {
    if (!pitch) {
      Rechazar(7, "destino de render con pitch 0");
      return nullptr;
    }
    const uint64_t clave = (uint64_t(base) << 20) | (uint64_t(formato) << 16) | pitch;
    auto it = destinos_.find(clave);
    if (it != destinos_.end()) {
      return &it->second;
    }
    // The same height as in Vulkan (see ObtenerDestino there): from the pitch, at least 720.
    const uint32_t alto = std::min(kAltoMaximoDestino, std::max<uint32_t>(720, (pitch + 15) & ~15u));
    ImagenD3D12 imagen;
    if (!Crear(imagen, pitch, alto, false)) {
      Rechazar(8, "no se pudo crear un destino de render");
      return nullptr;
    }
    REXLOG_INFO("[nativo] C2 D3D12: destino de render base {:03X}, formato {}, {}x{}", base, formato, pitch, alto);
    return &destinos_.emplace(clave, std::move(imagen)).first->second;
  }

  ImagenD3D12* ObtenerProfundidad(uint32_t base, uint32_t formato, uint32_t pitch) {
    if (!pitch) {
      Rechazar(11, "sin destino de profundidad (pitch 0)");
      return nullptr;
    }
    const uint64_t clave = (uint64_t(base) << 20) | (uint64_t(formato) << 16) | pitch;
    auto it = profundidades_.find(clave);
    if (it != profundidades_.end()) {
      return &it->second;
    }
    const uint32_t alto = std::min(kAltoMaximoDestino, std::max<uint32_t>(720, (pitch + 15) & ~15u));
    ImagenD3D12 imagen;
    if (!Crear(imagen, pitch, alto, true)) {
      Rechazar(12, "no se pudo crear un destino de profundidad");
      return nullptr;
    }
    REXLOG_INFO("[nativo] C2 D3D12: destino de profundidad base {:03X}, formato {}, {}x{}", base, formato, pitch,
                alto);
    return &profundidades_.emplace(clave, std::move(imagen)).first->second;
  }

  ResueltaD3D12* ObtenerResuelta(uint32_t base, uint32_t ancho, uint32_t alto, uint32_t formato, bool intercambio_rb,
                                 bool profundidad) {
    if (!ancho || !alto) {
      Rechazar(9, "copia a una textura de tamano 0");
      return nullptr;
    }
    auto it = resueltas_.find(base);
    if (it != resueltas_.end()) {
      if (it->second.imagen.ancho == ancho && it->second.imagen.alto == alto &&
          it->second.imagen.profundidad == profundidad) {
        it->second.formato_guest = formato;
        it->second.intercambio_rb = intercambio_rb;
        it->second.imagen.intercambio_rb = intercambio_rb;
        return &it->second;
      }
      // Another size or format at the same address: the old one lives until the GPU is done with it.
      Destruir(it->second.imagen);
      resueltas_.erase(it);
    }
    ResueltaD3D12 resuelta;
    if (!Crear(resuelta.imagen, ancho, alto, profundidad)) {
      Rechazar(10, "no se pudo crear una textura resuelta");
      return nullptr;
    }
    resuelta.formato_guest = formato;
    resuelta.intercambio_rb = intercambio_rb;
    resuelta.imagen.intercambio_rb = intercambio_rb;
    REXLOG_INFO("[nativo] C2 D3D12: textura resuelta en {:08X}, {}x{}, formato {}", base, ancho, alto, formato);
    return &resueltas_.emplace(base, std::move(resuelta)).first->second;
  }

  // --- Copies ----------------------------------------------------------------------------------------------

  void CopiarColor(const RegistrosCopia& reg, ImagenD3D12& destino_render, int32_t x0, int32_t y0, int32_t x1,
                   int32_t y1, uint32_t info_destino, uint32_t formato_destino) {
    const uint32_t pitch_destino = reg.rb_copy_dest_pitch & 0x3FFF;
    const uint32_t alto_destino = (reg.rb_copy_dest_pitch >> 16) & 0x3FFF;
    // 4 bytes per texel: base in multiples of 32 texels (GetResolveInfo).
    const uint32_t base_x = uint32_t(x0) & ~uint32_t(31);
    const uint32_t base_y = uint32_t(y0) & ~uint32_t(31);
    const uint32_t base = (reg.rb_copy_dest_base +
                           uint32_t(DesplazamientoMosaico2D(int32_t(base_x), int32_t(base_y), pitch_destino, 2))) &
                          0x1FFFFFFF;
    const uint32_t dx = uint32_t(x0) - base_x;
    const uint32_t dy = uint32_t(y0) - base_y;
    // The image takes the copy's width when the pitch is only that width rounded up to 32 (see Vulkan).
    const uint32_t ancho_copia = uint32_t(x1 - x0);
    const uint32_t ancho_imagen =
        x0 == 0 && ancho_copia < pitch_destino && ((ancho_copia + 31) & ~uint32_t(31)) == pitch_destino
            ? ancho_copia
            : pitch_destino;
    ResueltaD3D12* resuelta =
        ObtenerResuelta(base, ancho_imagen, alto_destino, formato_destino, (info_destino >> 24) & 0x1, false);
    if (!resuelta) {
      return;
    }
    if (base == nfsmw::reflejo_demanda::kDireccion) {
      nfsmw::reflejo_demanda::AnotarCopia();  // nfsmw_reflejo_bajo_demanda
    }
    Preparar(resuelta->imagen);
    // What the game asks for and what fits in the render target and in the texture.
    const uint32_t pedido_ancho =
        std::min(uint32_t(x1 - x0), destino_render.ancho - std::min<uint32_t>(x0, destino_render.ancho));
    const uint32_t pedido_alto =
        std::min(uint32_t(y1 - y0), destino_render.alto - std::min<uint32_t>(y0, destino_render.alto));
    const uint32_t cabe_ancho = resuelta->imagen.ancho > dx ? resuelta->imagen.ancho - dx : 0;
    const uint32_t cabe_alto = resuelta->imagen.alto > dy ? resuelta->imagen.alto - dy : 0;
    const uint32_t ancho = std::min(pedido_ancho, cabe_ancho);
    const uint32_t alto = std::min(pedido_alto, cabe_alto);
    if (!pedido_ancho || !pedido_alto || !cabe_ancho || !cabe_alto) {
      return;
    }
    ID3D12GraphicsCommandList* lista = Lista();
    // A scene larger than the texture (internal resolution above the front buffer's) is shrunk with a linear
    // draw, as Vulkan does with a blit; a mismatch of a few pixels is cropped.
    const bool encoger = pedido_ancho * 4 >= cabe_ancho * 5 || pedido_alto * 4 >= cabe_alto * 5;
    if (encoger) {
      D3D12_CPU_DESCRIPTOR_HANDLE cpu;
      D3D12_GPU_DESCRIPTOR_HANDLE gpu;
      if (!VistaLectura(destino_render, 1, cpu, gpu)) {
        return;
      }
      Transicion(destino_render, kEstadoLectura);
      Transicion(resuelta->imagen, D3D12_RESOURCE_STATE_RENDER_TARGET);
      const float rect[4] = {float(x0) / float(destino_render.ancho), float(y0) / float(destino_render.alto),
                             float(x0 + int32_t(pedido_ancho)) / float(destino_render.ancho),
                             float(y0 + int32_t(pedido_alto)) / float(destino_render.alto)};
      lista->SetGraphicsRootSignature(firma_copias_.Get());
      lista->SetPipelineState(pso_encoger_.Get());
      lista->SetGraphicsRoot32BitConstants(0, 4, rect, 0);
      lista->SetGraphicsRootDescriptorTable(1, gpu);
      lista->OMSetRenderTargets(1, &resuelta->imagen.vista, FALSE, nullptr);
      const D3D12_VIEWPORT vista = {float(dx), float(dy), float(cabe_ancho), float(cabe_alto), 0.0f, 1.0f};
      const D3D12_RECT recorte = {LONG(dx), LONG(dy), LONG(dx + cabe_ancho), LONG(dy + cabe_alto)};
      lista->RSSetViewports(1, &vista);
      lista->RSSetScissorRects(1, &recorte);
      lista->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      lista->DrawInstanced(3, 1, 0, 0);
      ++copias_;
      if (++reducciones_ <= 4) {
        REXLOG_INFO("[resolucion] D3D12: la escena de {}x{} se encoge a {}x{} al resolverla", pedido_ancho,
                    pedido_alto, cabe_ancho, cabe_alto);
      }
      LeerResuelta(reg, *resuelta, x0, y0, dx, dy, cabe_ancho, cabe_alto);
      return;
    }
    Transicion(destino_render, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Transicion(resuelta->imagen, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION destino = {};
    destino.pResource = resuelta->imagen.recurso.Get();
    destino.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION fuente = {};
    fuente.pResource = destino_render.recurso.Get();
    fuente.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const D3D12_BOX caja = {UINT(x0), UINT(y0), 0, UINT(x0) + ancho, UINT(y0) + alto, 1};
    lista->CopyTextureRegion(&destino, dx, dy, 0, &fuente, &caja);
    ++copias_;
    LeerResuelta(reg, *resuelta, x0, y0, dx, dy, ancho, alto);
  }

  // Depth copy: the rectangle of the depth render target to a resolved texture of the same format, at the
  // base GetResolveInfo computes (4 bytes per texel, like k_24_8). With a draw that writes SV_Depth (the stencil
  // is not copied: the game samples these textures for their depth).
  void CopiarProfundidad(const RegistrosCopia& reg, uint32_t pitch) {
    const uint32_t info_destino = reg.rb_copy_dest_info;
    if ((info_destino >> 3) & 0x1) {
      Rechazar(3, "copia a textura 3D o array: todavia no");
      return;
    }
    int32_t x0, y0, x1, y1;
    if (!Rectangulo(reg, pitch, x0, y0, x1, y1)) {
      return;
    }
    const uint32_t info = reg.rb_depth_info;
    ++copias_profundidad_;
    ImagenD3D12* profundidad = ObtenerProfundidad(info & 0xFFF, (info >> 16) & 0x1, pitch);
    if (!profundidad) {
      return;
    }
    Preparar(*profundidad);
    const uint32_t pitch_destino = reg.rb_copy_dest_pitch & 0x3FFF;
    const uint32_t alto_destino = (reg.rb_copy_dest_pitch >> 16) & 0x3FFF;
    const uint32_t base_x = uint32_t(x0) & ~uint32_t(31);
    const uint32_t base_y = uint32_t(y0) & ~uint32_t(31);
    const uint32_t base = (reg.rb_copy_dest_base +
                           uint32_t(DesplazamientoMosaico2D(int32_t(base_x), int32_t(base_y), pitch_destino, 2))) &
                          0x1FFFFFFF;
    const uint32_t dx = uint32_t(x0) - base_x;
    const uint32_t dy = uint32_t(y0) - base_y;
    const uint32_t formato_textura = ((info >> 16) & 0x1) ? 23 : 22;  // k_24_8_FLOAT : k_24_8
    ResueltaD3D12* resuelta = ObtenerResuelta(base, pitch_destino, alto_destino, formato_textura, false, true);
    if (!resuelta) {
      return;
    }
    Preparar(resuelta->imagen);
    if (uint32_t(x0) >= profundidad->ancho || uint32_t(y0) >= profundidad->alto || dx >= resuelta->imagen.ancho ||
        dy >= resuelta->imagen.alto) {
      return;
    }
    const uint32_t ancho =
        std::min({uint32_t(x1 - x0), profundidad->ancho - uint32_t(x0), resuelta->imagen.ancho - dx});
    const uint32_t alto = std::min({uint32_t(y1 - y0), profundidad->alto - uint32_t(y0), resuelta->imagen.alto - dy});
    if (!ancho || !alto) {
      return;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    if (!VistaLectura(*profundidad, 1, cpu, gpu)) {
      return;
    }
    Transicion(*profundidad, kEstadoLectura);
    Transicion(resuelta->imagen, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    ID3D12GraphicsCommandList* lista = Lista();
    const int32_t delta[4] = {x0 - int32_t(dx), y0 - int32_t(dy), 0, 0};
    lista->SetGraphicsRootSignature(firma_copias_.Get());
    lista->SetPipelineState(pso_profundidad_.Get());
    lista->SetGraphicsRoot32BitConstants(0, 4, delta, 0);
    lista->SetGraphicsRootDescriptorTable(1, gpu);
    lista->OMSetRenderTargets(0, nullptr, FALSE, &resuelta->imagen.vista);
    const D3D12_VIEWPORT vista = {float(dx), float(dy), float(ancho), float(alto), 0.0f, 1.0f};
    const D3D12_RECT recorte = {LONG(dx), LONG(dy), LONG(dx + ancho), LONG(dy + alto)};
    lista->RSSetViewports(1, &vista);
    lista->RSSetScissorRects(1, &recorte);
    lista->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    lista->DrawInstanced(3, 1, 0, 0);
    if (++copias_profundidad_anotadas_ <= 12) {
      REXLOG_INFO("[nativo] C2 D3D12 diag: copia de profundidad {}: destino {:03X} {}x{} ({},{}) {}x{} -> {:08X} "
                  "{}x{} ({},{}); borra despues {}",
                  copias_profundidad_anotadas_, info & 0xFFF, profundidad->ancho, profundidad->alto, x0, y0, ancho,
                  alto, base, resuelta->imagen.ancho, resuelta->imagen.alto, dx, dy, (reg.rb_copy_control >> 9) & 0x1);
    }
    ++copias_;
  }

  void BorrarProfundidad(const RegistrosCopia& reg, uint32_t pitch) {
    const uint32_t info = reg.rb_depth_info;
    ImagenD3D12* profundidad = ObtenerProfundidad(info & 0xFFF, (info >> 16) & 0x1, pitch);
    if (!profundidad) {
      return;
    }
    profundidad->preparada = true;  // the clear gives it contents
    BorrarProfundidadStencil(*profundidad, float(reg.rb_depth_clear >> 8) / 16777215.0f,
                             uint8_t(reg.rb_depth_clear & 0xFF));
    ++borrados_profundidad_;
  }

  // --- Read-backs (nfsmw_nativo_leer_resueltas_texels) -------------------------------------------------------

  void LeerResuelta(const RegistrosCopia& reg, ResueltaD3D12& resuelta, int32_t x0, int32_t y0, uint32_t dx,
                    uint32_t dy, uint32_t ancho, uint32_t alto) {
    const int32_t maximo = REXCVAR_GET(nfsmw_nativo_leer_resueltas_texels);
    if (maximo <= 0 || uint64_t(ancho) * alto > uint64_t(maximo) || resuelta.imagen.profundidad) {
      return;
    }
    // nfsmw_nativo_lecturas_cada: exposure changes slowly, the guest can keep the previous one.
    const uint64_t clave_destino = (uint64_t(reg.rb_copy_dest_base) << 28) ^ (uint64_t(ancho) << 14) ^ uint64_t(alto);
    const uint64_t cada = uint64_t(std::max(REXCVAR_GET(nfsmw_nativo_lecturas_cada), 1));
    if (copias_por_destino_[clave_destino]++ % cada != 0) {
      return;
    }
    LecturaD3D12 lectura;
    if (!lecturas_libres_.empty()) {
      lectura = std::move(lecturas_libres_.back());
      lecturas_libres_.pop_back();
    }
    const uint32_t paso_fila = (ancho * 4 + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1) &
                               ~uint32_t(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1);
    const uint64_t bytes = uint64_t(paso_fila) * alto;
    if (!lectura.bufer || lectura.capacidad < bytes) {
      contexto_->Diferir(std::move(lectura.bufer));
      D3D12_HEAP_PROPERTIES monton = {};
      monton.Type = D3D12_HEAP_TYPE_READBACK;
      D3D12_RESOURCE_DESC desc = {};
      desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      desc.Width = bytes;
      desc.Height = 1;
      desc.DepthOrArraySize = 1;
      desc.MipLevels = 1;
      desc.SampleDesc.Count = 1;
      desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      if (FAILED(contexto_->dispositivo()->CreateCommittedResource(&monton, D3D12_HEAP_FLAG_NONE, &desc,
                                                                   D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                   IID_PPV_ARGS(&lectura.bufer)))) {
        Rechazar(15, "no se pudo crear un bufer de lectura de vuelta");
        return;
      }
      lectura.capacidad = bytes;
    }
    Transicion(resuelta.imagen, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION destino = {};
    destino.pResource = lectura.bufer.Get();
    destino.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    destino.PlacedFootprint.Footprint = {kFormatoColor, ancho, alto, 1, paso_fila};
    D3D12_TEXTURE_COPY_LOCATION fuente = {};
    fuente.pResource = resuelta.imagen.recurso.Get();
    fuente.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    const D3D12_BOX caja = {dx, dy, 0, dx + ancho, dy + alto, 1};
    Lista()->CopyTextureRegion(&destino, 0, 0, 0, &fuente, &caja);
    lectura.envio = contexto_->EnvioActual();
    lectura.paso_fila = paso_fila;
    lectura.base = reg.rb_copy_dest_base;
    lectura.x0 = x0;
    lectura.y0 = y0;
    lectura.ancho = ancho;
    lectura.alto = alto;
    lectura.pitch = reg.rb_copy_dest_pitch & 0x3FFF;
    lectura.alto_destino = (reg.rb_copy_dest_pitch >> 16) & 0x3FFF;
    lectura.info = reg.rb_copy_dest_info;
    lecturas_pendientes_.push_back(std::move(lectura));
    if (lecturas_hechas_++ == 0) {
      REXLOG_INFO("[nativo] C2 D3D12: lectura de vuelta de texturas resueltas de hasta {} texels (la primera: "
                  "{:08X}, {}x{})",
                  maximo, reg.rb_copy_dest_base, ancho, alto);
    }
  }

  // The read-backs whose submission the GPU has finished go to guest memory, in order.
  void EscribirLecturas() {
    const uint64_t completado = contexto_->EnvioCompletado();
    size_t hechas = 0;
    for (; hechas < lecturas_pendientes_.size(); ++hechas) {
      LecturaD3D12& l = lecturas_pendientes_[hechas];
      if (l.envio > completado) {
        break;  // the following ones were recorded later
      }
      const D3D12_RANGE rango = {0, SIZE_T(l.paso_fila) * l.alto};
      void* mapeado = nullptr;
      if (SUCCEEDED(l.bufer->Map(0, &rango, &mapeado)) && mapeado) {
        const auto* datos = static_cast<const uint8_t*>(mapeado);
        if (l.paso_fila != l.ancho * 4) {
          compacto_.resize(size_t(l.ancho) * l.alto * 4);
          for (uint32_t fila = 0; fila < l.alto; ++fila) {
            std::memcpy(compacto_.data() + size_t(fila) * l.ancho * 4, datos + size_t(fila) * l.paso_fila,
                        size_t(l.ancho) * 4);
          }
          datos = compacto_.data();
        }
        EscribirTexelsEnGuest(memoria_->TranslatePhysical(0), datos, l.base, l.x0, l.y0, l.ancho, l.alto, l.pitch,
                              l.alto_destino, l.info);
        const D3D12_RANGE nada = {0, 0};
        l.bufer->Unmap(0, &nada);
        ++lecturas_escritas_;
      }
      lecturas_libres_.push_back(std::move(l));
    }
    lecturas_pendientes_.erase(lecturas_pendientes_.begin(), lecturas_pendientes_.begin() + ptrdiff_t(hechas));
  }

  // --- Output ----------------------------------------------------------------------------------------------

  // The same table as RecalcularRampa in nfsmw_nativo_destinos.cpp: the game's ramp followed by the
  // single-channel post-processing (GoldenEye-Recomp's formula and order).
  void RecalcularRampa() {
    const nfsmw::ajustes::Posproceso& p = posproceso_;
    graduacion_ = p.activo && (p.saturacion != 1.0f || p.vibracion != 0.0f || p.vineta > 0.0f || p.lineas > 0.0f);
    const float tinte[3] = {p.tinte_r, p.tinte_g, p.tinte_b};
    const float inversa_gamma = p.gamma > 0.0f ? 1.0f / p.gamma : 1.0f;
    for (uint32_t i = 0; i < 256; ++i) {
      for (uint32_t c = 0; c < 3; ++c) {
        float x = rampa_gamma_ ? float(rampa_juego_[i][c] & 0x3FF) / 1023.0f : float(i) / 255.0f;
        if (p.activo) {
          x += c == 0 ? p.temperatura * 0.10f : c == 2 ? -p.temperatura * 0.10f : 0.0f;
          x += p.brillo;
          x = (x - 0.5f) * p.contraste + 0.5f;
          x = x + (x * tinte[c] - x) * p.tinte;
          if (!graduacion_) {
            x = std::clamp(std::pow(std::max(x, 0.0001f), inversa_gamma), 0.0f, 1.0f);
          }
        }
        rampa_valores_[i * 4 + c] = x;
      }
      rampa_valores_[i * 4 + 3] = 1.0f;
    }
    const size_t extra = 256 * 4;
    rampa_valores_[extra] = p.saturacion;
    rampa_valores_[extra + 1] = p.vibracion;
    rampa_valores_[extra + 2] = inversa_gamma;
    rampa_valores_[extra + 3] = 0.0f;
    rampa_valores_[extra + 4] = p.vineta;
    rampa_valores_[extra + 5] = p.lineas;
    rampa_valores_[extra + 6] = 0.0f;
    rampa_valores_[extra + 7] = 0.0f;
  }

  // The output pass into the presenter's texture (in kGuestOutputInternalState, left in it).
  bool PintarSalida(ID3D12Resource* salida, ImagenD3D12& origen, uint32_t ancho, uint32_t alto) {
    if (!salida) {
      return false;
    }
    if (const uint64_t version = nfsmw::ajustes::VersionPosproceso(); version != version_posproceso_) {
      version_posproceso_ = version;
      posproceso_ = nfsmw::ajustes::LeerPosproceso();
      RecalcularRampa();
    }
    ID3D12GraphicsCommandList* lista = Lista();
    if (!lista) {
      return false;
    }
    D3D12_GPU_VIRTUAL_ADDRESS rampa = 0;
    uint8_t* datos_rampa = contexto_->Subir(sizeof(rampa_valores_), D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, rampa);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    if (!datos_rampa || !VistaLectura(origen, 2, cpu, gpu)) {
      return Rechazar(16, "sin memoria de subida o descriptores para la salida");
    }
    std::memcpy(datos_rampa, rampa_valores_.data(), sizeof(rampa_valores_));
    D3D12_UNORDERED_ACCESS_VIEW_DESC vista = {};
    vista.Format = D3D12Presenter::kGuestOutputFormat;
    vista.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    contexto_->dispositivo()->CreateUnorderedAccessView(
        salida, nullptr, &vista, contexto_->provider().OffsetViewDescriptor(cpu, 1));

    Transicion(origen, kEstadoLectura);
    D3D12_RESOURCE_BARRIER barrera = {};
    barrera.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrera.Transition.pResource = salida;
    barrera.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrera.Transition.StateBefore = D3D12Presenter::kGuestOutputInternalState;
    barrera.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    lista->ResourceBarrier(1, &barrera);

    // nfsmw_antialiasing = fxaa: smooths the game image's edges before the table (partly replaces the 360's MSAA).
    const bool fxaa = nfsmw::ajustes::AntialiasingFxaa();
    if (fxaa != fxaa_anotado_) {
      fxaa_anotado_ = fxaa;
      REXLOG_INFO("[nativo] C2 D3D12: antialiasing en la salida: {}", fxaa ? "FXAA" : "ninguno");
    }
    uint32_t constantes[kConstantesSalida] = {};
    constantes[0] = ancho == origen.ancho && alto == origen.alto;
    constantes[1] = graduacion_;
    constantes[2] = fxaa;
    constantes[4] = 0;  // desplazamiento
    constantes[5] = 0;
    const float inverso[2] = {1.0f / float(ancho), 1.0f / float(alto)};
    std::memcpy(&constantes[6], inverso, sizeof(inverso));
    constantes[8] = ancho;
    constantes[9] = alto;
    lista->SetComputeRootSignature(firma_salida_.Get());
    lista->SetPipelineState(pso_salida_.Get());
    lista->SetComputeRootConstantBufferView(0, rampa);
    lista->SetComputeRoot32BitConstants(1, kConstantesSalida, constantes, 0);
    lista->SetComputeRootDescriptorTable(2, gpu);
    lista->Dispatch((ancho + 7) / 8, (alto + 7) / 8, 1);

    barrera.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    barrera.Transition.StateAfter = D3D12Presenter::kGuestOutputInternalState;
    lista->ResourceBarrier(1, &barrera);
    return true;
  }

  nfsmw::d3d12::ContextoD3D12* contexto_;
  rex::memory::Memory* memoria_;

  std::unordered_map<uint64_t, ImagenD3D12> destinos_;
  std::unordered_map<uint64_t, ImagenD3D12> profundidades_;
  std::unordered_map<uint32_t, ResueltaD3D12> resueltas_;

  std::vector<LecturaD3D12> lecturas_pendientes_;
  std::vector<LecturaD3D12> lecturas_libres_;
  std::vector<uint8_t> compacto_;
  std::unordered_map<uint64_t, uint64_t> copias_por_destino_;
  uint64_t lecturas_hechas_ = 0;
  uint64_t lecturas_escritas_ = 0;

  // Pipelines.
  ComPtr<ID3D12RootSignature> firma_salida_;
  ComPtr<ID3D12RootSignature> firma_copias_;
  ComPtr<ID3D12PipelineState> pso_salida_;
  ComPtr<ID3D12PipelineState> pso_encoger_;
  ComPtr<ID3D12PipelineState> pso_profundidad_;

  // Output.
  bool fxaa_anotado_ = false;
  bool rampa_gamma_ = true;
  bool graduacion_ = false;
  std::array<std::array<uint16_t, 3>, 256> rampa_juego_{};
  std::array<float, 256 * 4 + 8> rampa_valores_{};
  nfsmw::ajustes::Posproceso posproceso_;
  uint64_t version_posproceso_ = ~uint64_t(0);

  // Counters (C2 report).
  uint64_t copias_ = 0;
  uint64_t borrados_ = 0;
  uint64_t presentados_ = 0;
  uint64_t rechazos_ = 0;
  uint64_t copias_profundidad_ = 0;
  uint64_t borrados_profundidad_ = 0;
  uint64_t reducciones_ = 0;
  uint32_t copias_profundidad_anotadas_ = 0;
  uint64_t dibujos_rechazados_ = 0;
  std::unordered_set<uint32_t> avisados_;
  // Declared last: destroyed first (its descriptor tables point at these images' views).
  std::unique_ptr<DibujosD3D12> dibujos_;
};

}  // namespace

std::unique_ptr<DestinosNativos> CrearDestinosD3D12(nfsmw::d3d12::ContextoD3D12* contexto,
                                                    rex::memory::Memory* memoria) {
  if (!contexto || !memoria) {
    return nullptr;
  }
  auto destinos = std::make_unique<DestinosD3D12>(contexto, memoria);
  if (!destinos->Inicializar()) {
    return nullptr;
  }
  return destinos;
}

}  // namespace nfsmw::nativo
