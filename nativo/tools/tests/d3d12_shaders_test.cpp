// Converts every shader of the Vulkan library (nfsmw_shaders.nfsp) to HLSL with app/src/nfsmw_d3d12_shaders.cpp,
// the same code the D3D12 backend runs, compiles each one to DXIL with dxcompiler.dll, and creates on this PC's
// GPU one D3D12 pipeline per pixel shader with a vertex shader that writes what it reads, using the backend's
// root signature. D3D12 links the stages by signature registers, so this is what proves the vertex shader
// outputs and the pixel shader inputs agree.
//
//   S=sdk/thirdparty  (from nativo/, with the VS environment and its LLVM on the PATH)
//   clang++ -std=c++20 -O1 -I app/src -I $S/spirv-cross -I $S/xxHash -I $S/dxc/include
//     tools/tests/d3d12_shaders_test.cpp app/src/nfsmw_d3d12_shaders.cpp app/src/nfsmw_shader_library.cpp
//     $S/spirv-cross/spirv_cross.cpp $S/spirv-cross/spirv_parser.cpp $S/spirv-cross/spirv_cross_parsed_ir.cpp
//     $S/spirv-cross/spirv_cfg.cpp $S/spirv-cross/spirv_glsl.cpp $S/spirv-cross/spirv_hlsl.cpp
//     -ld3d12 -o d3d12_shaders_test.exe
//   d3d12_shaders_test <nfsmw_shaders.nfsp> <output folder> [dxcompiler.dll]
//
// It writes <number>.hlsl for every shader (vertex shaders with the most outputs they are tried with) and
// pares/<number>.vs.hlsl + .ps.hlsl for every pair it builds.
#include "nfsmw_d3d12_shaders.h"
#include "nfsmw_shader_library.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

// The backend's root signature (nfsmw_d3d12_shaders.h, kParametro*).
ID3D12RootSignature* CrearFirmaRaiz(ID3D12Device* dispositivo) {
  D3D12_DESCRIPTOR_RANGE rangos[4] = {};
  for (uint32_t i = 0; i < 3; ++i) {
    rangos[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    rangos[i].NumDescriptors = UINT_MAX;
    rangos[i].BaseShaderRegister = 0;
    rangos[i].RegisterSpace = i;
  }
  rangos[3].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  rangos[3].NumDescriptors = UINT_MAX;
  D3D12_ROOT_PARAMETER parametros[nfsmw::d3d12::kParametros] = {};
  for (uint32_t i = 0; i < 3; ++i) {
    parametros[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parametros[i].Descriptor.ShaderRegister = i;
    parametros[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  }
  for (uint32_t i = 0; i < 4; ++i) {
    auto& p = parametros[nfsmw::d3d12::kParametroTex2D + i];
    p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    p.DescriptorTable.NumDescriptorRanges = 1;
    p.DescriptorTable.pDescriptorRanges = &rangos[i];
    p.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  }
  D3D12_ROOT_SIGNATURE_DESC desc = {};
  desc.NumParameters = nfsmw::d3d12::kParametros;
  desc.pParameters = parametros;
  desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
  ID3DBlob* blob = nullptr;
  ID3DBlob* error = nullptr;
  if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error))) {
    std::fprintf(stderr, "firma raiz: %s\n", error ? static_cast<const char*>(error->GetBufferPointer()) : "?");
    return nullptr;
  }
  ID3D12RootSignature* firma = nullptr;
  dispositivo->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&firma));
  blob->Release();
  return firma;
}

// Messages of the debug layer since the last call (if it is installed).
std::string MensajesDepuracion(ID3D12InfoQueue* cola) {
  std::string texto;
  if (!cola) return texto;
  const UINT64 n = cola->GetNumStoredMessages();
  for (UINT64 i = 0; i < n; ++i) {
    SIZE_T tam = 0;
    cola->GetMessage(i, nullptr, &tam);
    std::vector<uint8_t> datos(tam);
    auto* m = reinterpret_cast<D3D12_MESSAGE*>(datos.data());
    if (SUCCEEDED(cola->GetMessage(i, m, &tam)) && m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
      texto.append(m->pDescription, m->DescriptionByteLength ? m->DescriptionByteLength - 1 : 0);
      texto += '\n';
    }
  }
  cola->ClearStoredMessages();
  return texto;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "uso: d3d12_shaders_test <biblioteca .nfsp> <salida> [dxcompiler.dll]\n");
    return 2;
  }
  nfsmw::native::BibliotecaShaders biblioteca;
  try {
    biblioteca.Cargar(std::filesystem::path(argv[1]));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "biblioteca: %s\n", e.what());
    return 1;
  }
  const std::filesystem::path salida(argv[2]);
  std::filesystem::create_directories(salida / "pares");

  nfsmw::d3d12::CompiladorDxil dxc;
  const std::wstring dll = argc > 3 ? std::filesystem::path(argv[3]).wstring() : L"dxcompiler.dll";
  if (!dxc.Iniciar(dll.c_str())) {
    std::fprintf(stderr, "%s\n", dxc.error().c_str());
    return 1;
  }

  // Typical specializations: everything off, and alpha test + constants by UBO + 1/size by constant + ">=".
  const uint32_t kEspecializaciones[] = {0x00000000u, 0x00060302u};
  uint32_t fallos = 0;
  double ms_compilar = 0;
  uint32_t compilados = 0;
  const auto compilar = [&](const std::string& fuente, bool vertices, uint32_t n, const char* que) {
    std::vector<uint8_t> ultimo;
    for (uint32_t e : kEspecializaciones) {
      const auto t0 = std::chrono::steady_clock::now();
      auto dxil = dxc.Compilar(fuente, vertices, e);
      ms_compilar += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      ++compilados;
      if (dxil.empty()) {
        std::fprintf(stderr, "FALLO %u (%s, especializacion %08x): DXC: %s\n", n, que, e, dxc.error().c_str());
        ++fallos;
        return std::vector<uint8_t>();
      }
      ultimo = std::move(dxil);
    }
    return ultimo;  // the one with the typical specialization, for the pipelines
  };

  // 1. Pixel shaders: their input locations are the masks the vertex shaders are tried with.
  struct Ps {
    uint32_t n;
    uint64_t mascara;
    std::string fuente;
    std::vector<uint8_t> dxil;
  };
  std::vector<Ps> pixeles;
  std::set<uint64_t> mascaras;
  uint32_t numero = 0, vertices = 0;
  for (const auto& shader : biblioteca.shaders()) {
    const uint32_t n = numero++;
    if (shader.vertices) continue;
    const auto hlsl = nfsmw::d3d12::ConvertirAHlsl(shader.spirv, false);
    if (!hlsl.ok) {
      std::fprintf(stderr, "FALLO %u (PS): %s\n", n, hlsl.error.c_str());
      ++fallos;
      continue;
    }
    std::ofstream(salida / (std::to_string(n) + ".hlsl"), std::ios::binary) << hlsl.fuente;
    auto dxil = compilar(hlsl.fuente, false, n, "PS");
    if (dxil.empty()) continue;
    mascaras.insert(hlsl.ubicaciones);
    pixeles.push_back({n, hlsl.ubicaciones, hlsl.fuente, std::move(dxil)});
  }

  // 2. Vertex shaders, with every pixel shader mask: those it can feed, and those it cannot (zero outputs added).
  // Pair of a mask = the first vertex shader that writes all of it.
  struct Vs {
    uint32_t n;
    uint64_t mascara;
    uint64_t entradas;
    uint64_t enteras;
    uint64_t con_signo;
    uint64_t rellenas;
    std::string fuente;
    std::vector<uint8_t> dxil;
  };
  std::vector<Vs> combinaciones;
  std::map<uint64_t, size_t> pares;  // mask -> index in combinaciones
  uint32_t con_relleno = 0;
  for (uint32_t n = 0; n < biblioteca.shaders().size(); ++n) {
    const auto& shader = biblioteca.shaders()[n];
    if (!shader.vertices) continue;
    ++vertices;
    const auto completo = nfsmw::d3d12::ConvertirAHlsl(shader.spirv, true);
    if (!completo.ok) {
      std::fprintf(stderr, "FALLO %u (VS): %s\n", n, completo.error.c_str());
      ++fallos;
      continue;
    }
    if (completo.parametros & ~((1u << nfsmw::d3d12::kParametroVertices) | (1u << nfsmw::d3d12::kParametroCompartidas))) {
      std::fprintf(stderr, "FALLO %u: un vertex shader con texturas o con el bloque del PS (%x)\n", n, completo.parametros);
      ++fallos;
    }
    std::ofstream(salida / (std::to_string(n) + ".hlsl"), std::ios::binary) << completo.fuente;
    if (compilar(completo.fuente, true, n, "VS completo").empty()) continue;
    for (uint64_t mascara : mascaras) {
      const auto hlsl = nfsmw::d3d12::ConvertirAHlsl(shader.spirv, true, mascara);
      const uint64_t faltan = mascara & ~completo.ubicaciones;
      if (!hlsl.ok || hlsl.ubicaciones != mascara || hlsl.rellenas != faltan) {
        std::fprintf(stderr, "FALLO %u (VS, mascara %llx): %s\n", n, (unsigned long long)mascara, hlsl.error.c_str());
        ++fallos;
        continue;
      }
      auto dxil = compilar(hlsl.fuente, true, n, "VS con mascara");
      if (dxil.empty()) continue;
      con_relleno += faltan != 0;
      if (!faltan && !pares.count(mascara)) pares[mascara] = combinaciones.size();
      combinaciones.push_back({n, mascara, hlsl.entradas, hlsl.entradas_enteras, hlsl.entradas_con_signo, faltan, hlsl.fuente, std::move(dxil)});
    }
  }
  std::printf("%u shaders (%u VS, %u PS), %u compilaciones DXC en %.0f ms (%.1f ms de media)\n", numero, vertices,
              numero - vertices, compilados, ms_compilar, compilados ? ms_compilar / compilados : 0.0);

  // 3. Pipelines on this PC's GPU.
  ID3D12Debug* depuracion = nullptr;
  if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&depuracion)))) depuracion->EnableDebugLayer();
  ID3D12Device* dispositivo = nullptr;
  if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dispositivo)))) {
    std::fprintf(stderr, "sin dispositivo D3D12 de nivel 11.0\n");
    return 1;
  }
  ID3D12InfoQueue* cola = nullptr;
  dispositivo->QueryInterface(IID_PPV_ARGS(&cola));
  D3D12_FEATURE_DATA_D3D12_OPTIONS opciones = {};
  dispositivo->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &opciones, sizeof(opciones));
  D3D12_FEATURE_DATA_SHADER_MODEL modelo = {D3D_SHADER_MODEL_6_0};
  dispositivo->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &modelo, sizeof(modelo));
  std::printf("dispositivo: binding tier %d, shader model %x, capa de depuracion %s\n",
              int(opciones.ResourceBindingTier), unsigned(modelo.HighestShaderModel), cola ? "si" : "no");
  ID3D12RootSignature* firma = CrearFirmaRaiz(dispositivo);
  if (!firma) return 1;
  MensajesDepuracion(cola);

  // Creates the pipeline of that pair; false (and the reason on stderr) if the device refuses it.
  const auto crear = [&](const Vs& vs, const Ps& ps) {
    std::vector<D3D12_INPUT_ELEMENT_DESC> entradas;
    for (uint32_t loc = 0; loc < 64; ++loc) {
      if (!(vs.entradas >> loc & 1)) continue;
      const DXGI_FORMAT formato = vs.con_signo >> loc & 1 ? DXGI_FORMAT_R32G32B32A32_SINT
                                  : vs.enteras >> loc & 1 ? DXGI_FORMAT_R32G32B32A32_UINT
                                                          : DXGI_FORMAT_R32G32B32A32_FLOAT;
      entradas.push_back({"TEXCOORD", loc, formato, 0, D3D12_APPEND_ALIGNED_ELEMENT,
                          D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = firma;
    desc.VS = {vs.dxil.data(), vs.dxil.size()};
    desc.PS = {ps.dxil.data(), ps.dxil.size()};
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    for (uint32_t i = 1; i < 4; ++i) desc.BlendState.RenderTarget[i] = desc.BlendState.RenderTarget[0];
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    desc.InputLayout = {entradas.data(), UINT(entradas.size())};
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 4;
    for (uint32_t i = 0; i < 4; ++i) desc.RTVFormats[i] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.SampleDesc.Count = 1;
    ID3D12PipelineState* pso = nullptr;
    const HRESULT hr = dispositivo->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
    const std::string mensajes = MensajesDepuracion(cola);
    if (pso) pso->Release();
    if (FAILED(hr) || !mensajes.empty()) {
      std::fprintf(stderr, "FALLO pipeline PS %u + VS %u con mascara %llx (hr %08lx)\n%s", ps.n, vs.n,
                   (unsigned long long)vs.mascara, (unsigned long)hr, mensajes.c_str());
      ++fallos;
      return 0u;
    }
    return 1u;
  };

  // a) Every pixel shader with its pair.
  uint32_t pipelines = 0, sin_pareja = 0;
  std::map<uint64_t, const Ps*> representante;  // first pixel shader of each mask
  for (const auto& ps : pixeles) {
    representante.emplace(ps.mascara, &ps);
    const auto it = pares.find(ps.mascara);
    if (it == pares.end()) {
      ++sin_pareja;
      continue;
    }
    const Vs& vs = combinaciones[it->second];
    const auto base = salida / "pares" / std::to_string(ps.n);
    std::ofstream(base.string() + ".ps.hlsl", std::ios::binary) << ps.fuente;
    std::ofstream(base.string() + ".vs.hlsl", std::ios::binary) << vs.fuente;
    pipelines += crear(vs, ps);
  }
  // b) Every vertex shader with every mask, also those it does not write all of, with that mask's first PS.
  uint32_t combinadas = 0;
  bool escrita = false;
  for (const auto& vs : combinaciones) {
    combinadas += crear(vs, *representante[vs.mascara]);
    if (vs.rellenas && !escrita) {
      std::ofstream(salida / "relleno.vs.hlsl", std::ios::binary) << vs.fuente;
      escrita = true;
    }
  }
  std::printf("pipelines: %u de %zu PS con su pareja (sin VS compatible: %u); %u de %zu VS x mascara (%u con relleno); "
              "%zu mascaras de PS distintas\n",
              pipelines, pixeles.size(), sin_pareja, combinadas, combinaciones.size(), con_relleno, mascaras.size());
  std::printf("%u fallos\n", fallos);
  return fallos ? 1 : 0;
}
