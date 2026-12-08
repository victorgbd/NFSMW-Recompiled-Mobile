// nfsmw - Direct3D 12 backend: the library's SPIR-V as HLSL, compiled to DXIL (see the header).
#include "nfsmw_d3d12_shaders.h"

#include <spirv_hlsl.hpp>

#include <bit>
#include <cstdio>
#include <exception>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>
#include <dxcapi.h>
#include <d3dcompiler.h>
#endif

namespace nfsmw::d3d12 {
namespace {

using spirv_cross::CompilerHLSL;
using spirv_cross::HLSLResourceBinding;

// Root parameter of each SPIR-V (set, binding), or -1 if the library never uses it.
int Parametro(uint32_t set, uint32_t binding) {
  if (set <= 2 && binding == 0) return int(kParametroTex2D + set);
  if (set == 3 && binding == 0) return int(kParametroSamplers);
  if (set == 4 && binding <= 2) return int(kParametroVertices + binding);
  return -1;
}

// Removes the line of `fuente` that starts at `inicio` (with its '\n').
void QuitarLinea(std::string& fuente, size_t inicio) {
  const size_t fin = fuente.find('\n', inicio);
  fuente.erase(inicio, fin == std::string::npos ? std::string::npos : fin - inicio + 1);
}

/*
 * Drops the vertex shader outputs at those locations. SPIRV-Cross has mask_stage_output_by_location, but this
 * version's HLSL backend ignores it, so it is done on the text: each output is one member of SPIRV_Cross_Output,
 * `    <type> <name> : TEXCOORD<location>;`, copied in main by `    stage_output.<name> = <name>;`. Without
 * both lines the variable is a private global and what is written to it is dead. Returns how many it removed.
 */
uint32_t QuitarSalidas(std::string& fuente, uint64_t ubicaciones) {
  const size_t estructura = fuente.find("struct SPIRV_Cross_Output\n{\n");
  if (estructura == std::string::npos) return 0;
  uint32_t quitadas = 0;
  for (uint32_t ubicacion = 0; ubicacion < 64; ++ubicacion) {
    if (!(ubicaciones >> ubicacion & 1)) continue;
    const std::string semantica = " : TEXCOORD" + std::to_string(ubicacion) + ";\n";
    const size_t fin_estructura = fuente.find("\n};\n", estructura);
    const size_t s = fuente.find(semantica, estructura);
    if (s == std::string::npos || s > fin_estructura) return quitadas;
    const size_t inicio = fuente.rfind('\n', s) + 1;
    const std::string_view declaracion(fuente.data() + inicio, s - inicio);  // "    float4 out_var_X"
    const size_t espacio = declaracion.rfind(' ');
    if (espacio == std::string_view::npos) return quitadas;
    const std::string nombre(declaracion.substr(espacio + 1));
    QuitarLinea(fuente, inicio);
    const std::string copia = "    stage_output." + nombre + " = " + nombre + ";\n";
    const size_t c = fuente.find(copia);
    if (c == std::string::npos) return quitadas;
    QuitarLinea(fuente, c);
    ++quitadas;
  }
  return quitadas;
}

// Location of a member line of SPIRV_Cross_Output (`... : TEXCOORD<n>;`), or -1 (SV_Position and the like).
int UbicacionMiembro(std::string_view linea) {
  static constexpr std::string_view kSemantica = " : TEXCOORD";
  const size_t p = linea.find(kSemantica);
  if (p == std::string_view::npos) return -1;
  int n = 0;
  size_t i = p + kSemantica.size();
  if (i >= linea.size() || linea[i] < '0' || linea[i] > '9') return -1;
  for (; i < linea.size() && linea[i] >= '0' && linea[i] <= '9'; ++i) n = n * 10 + (linea[i] - '0');
  return n;
}

/*
 * Adds zero outputs at those locations: the pixel shader reads them and the vertex shader does not write them.
 * Vulkan allows it (the value is undefined); D3D12 refuses the pipeline. Each one goes in location order, since
 * both signatures are packed in declaration order and must come out alike. Returns how many it added.
 */
uint32_t RellenarSalidas(std::string& fuente, uint64_t ubicaciones) {
  const size_t estructura = fuente.find("struct SPIRV_Cross_Output\n{\n");
  const size_t retorno = fuente.find("    return stage_output;\n");
  if (estructura == std::string::npos || retorno == std::string::npos || !ubicaciones) return 0;
  uint32_t anadidas = 0;
  std::string copias;
  for (uint32_t ubicacion = 0; ubicacion < 64; ++ubicacion) {
    if (!(ubicaciones >> ubicacion & 1)) continue;
    // Before the first member with a greater location or without one (SV_Position goes last).
    size_t donde = std::string::npos;
    const size_t fin_estructura = fuente.find("\n};\n", estructura);
    for (size_t inicio = fuente.find('\n', estructura + 26) + 1; inicio <= fin_estructura;) {
      const size_t fin = fuente.find('\n', inicio);
      const int otra = UbicacionMiembro(std::string_view(fuente.data() + inicio, fin - inicio));
      if (otra < 0 || otra > int(ubicacion)) {
        donde = inicio;
        break;
      }
      inicio = fin + 1;
    }
    if (donde == std::string::npos) donde = fin_estructura + 1;
    const std::string nombre = "nfsmw_relleno_" + std::to_string(ubicacion);
    fuente.insert(donde, "    float4 " + nombre + " : TEXCOORD" + std::to_string(ubicacion) + ";\n");
    copias += "    stage_output." + nombre + " = 0.0f.xxxx;\n";
    ++anadidas;
  }
  fuente.insert(fuente.find("    return stage_output;\n"), copias);
  return anadidas;
}

/*
 * The shared block is 488 bytes (1/size of the 16 texture registers ends at byte 360 + 16 * 8), but
 * shader_common.h declares 23 float4: the 1/size of registers 2 and up is read past the end. Vulkan does not mind
 * as long as the bound range covers it; DXC crashes on the constant index out of range ("llvm::cast<X>()
 * argument of incompatible type"). 31 float4 = 496 bytes, as in the GLES library.
 */
bool AgrandarCompartidas(std::string& fuente) {
  static constexpr std::string_view kDeclarada = "float4 g_UboCompartidas_v[23] :";
  const size_t p = fuente.find(kDeclarada);
  if (p == std::string::npos) return fuente.find("g_UboCompartidas_v[") == std::string::npos;
  fuente.replace(p, kDeclarada.size(), "float4 g_UboCompartidas_v[31] :");
  return true;
}

HLSLResourceBinding Enlace(spv::ExecutionModel etapa, uint32_t set, uint32_t binding) {
  HLSLResourceBinding b;
  b.stage = etapa;
  b.desc_set = set;
  b.binding = binding;
  if (set <= 2) {
    b.srv.register_space = set;
    b.srv.register_binding = 0;
  } else if (set == 3) {
    b.sampler.register_space = 0;
    b.sampler.register_binding = 0;
  } else {
    b.cbv.register_space = 0;
    b.cbv.register_binding = binding;
  }
  return b;
}

}  // namespace

ShaderHlsl ConvertirAHlsl(std::span<const uint32_t> spirv, bool vertices, uint64_t salidas_vs, bool sm51) {
  ShaderHlsl resultado;
  try {
    CompilerHLSL compilador(spirv.data(), spirv.size());
    // Only what the entry point really uses: the translator declares every register.
    const auto activas = compilador.get_active_interface_variables();
    compilador.set_enabled_interface_variables(activas);

    auto comunes = compilador.get_common_options();
    comunes.vertex.flip_vert_y = vertices;
    comunes.vertex.fixup_clipspace = false;
    compilador.set_common_options(comunes);
    CompilerHLSL::Options o;
    o.shader_model = sm51 ? 51 : 60;
    o.point_size_compat = true;
    compilador.set_hlsl_options(o);

    const auto etapa = vertices ? spv::ExecutionModelVertex : spv::ExecutionModelFragment;
    const auto recursos = compilador.get_shader_resources(activas);
    if (!recursos.push_constant_buffers.empty() || !recursos.storage_buffers.empty() ||
        !recursos.storage_images.empty()) {
      resultado.error = "el modulo usa push constants, storage buffers o imagenes de almacenamiento";
      return resultado;
    }
    const auto registrar = [&](const spirv_cross::SmallVector<spirv_cross::Resource>& lista) {
      for (const auto& r : lista) {
        const uint32_t set = compilador.get_decoration(r.id, spv::DecorationDescriptorSet);
        const uint32_t binding = compilador.get_decoration(r.id, spv::DecorationBinding);
        const int p = Parametro(set, binding);
        if (p < 0) {
          resultado.error = "recurso inesperado: " + r.name + " (set " + std::to_string(set) + ", binding " +
                            std::to_string(binding) + ")";
          return false;
        }
        compilador.add_hlsl_resource_binding(Enlace(etapa, set, binding));
        resultado.parametros |= 1u << p;
      }
      return true;
    };
    if (!recursos.sampled_images.empty()) {
      // The library keeps textures and samplers apart (HLSL style); a combined one would need its own table.
      resultado.error = "el modulo usa samplers combinados";
      return resultado;
    }
    if (!registrar(recursos.uniform_buffers) || !registrar(recursos.separate_images) ||
        !registrar(recursos.separate_samplers)) {
      return resultado;
    }

    uint64_t quitar = 0;
    for (const auto& variable : vertices ? recursos.stage_outputs : recursos.stage_inputs) {
      if (!compilador.has_decoration(variable.id, spv::DecorationLocation)) continue;
      const uint32_t ubicacion = compilador.get_decoration(variable.id, spv::DecorationLocation);
      if (ubicacion >= 64) {
        resultado.error = "ubicacion de interfaz fuera de rango: " + variable.name;
        return resultado;
      }
      if (vertices && !(salidas_vs >> ubicacion & 1)) {
        quitar |= uint64_t(1) << ubicacion;
        continue;
      }
      resultado.ubicaciones |= uint64_t(1) << ubicacion;
    }
    if (vertices) {
      for (const auto& variable : recursos.stage_inputs) {
        if (!compilador.has_decoration(variable.id, spv::DecorationLocation)) continue;
        const uint32_t ubicacion = compilador.get_decoration(variable.id, spv::DecorationLocation);
        if (ubicacion >= 64) {
          resultado.error = "entrada de vertices fuera de rango: " + variable.name;
          return resultado;
        }
        resultado.entradas |= uint64_t(1) << ubicacion;
        const auto base = compilador.get_type(variable.base_type_id).basetype;
        if (base == spirv_cross::SPIRType::UInt || base == spirv_cross::SPIRType::Int) {
          resultado.entradas_enteras |= uint64_t(1) << ubicacion;
          if (base == spirv_cross::SPIRType::Int) resultado.entradas_con_signo |= uint64_t(1) << ubicacion;
        }
      }
    }

    resultado.fuente = compilador.compile();
    if (QuitarSalidas(resultado.fuente, quitar) != uint32_t(std::popcount(quitar))) {
      resultado.error = "no se encontraron todas las salidas que habia que quitar";
      return resultado;
    }
    if (vertices && salidas_vs != ~uint64_t(0)) {
      resultado.rellenas = salidas_vs & ~resultado.ubicaciones;
      if (RellenarSalidas(resultado.fuente, resultado.rellenas) != uint32_t(std::popcount(resultado.rellenas))) {
        resultado.error = "no se pudieron anadir las salidas de relleno";
        return resultado;
      }
      resultado.ubicaciones |= resultado.rellenas;
    }
    if (!AgrandarCompartidas(resultado.fuente)) {
      resultado.error = "el bloque de constantes compartidas no tiene la declaracion esperada";
      return resultado;
    }
    resultado.ok = true;
  } catch (const std::exception& e) {
    resultado.error = e.what();
  }
  return resultado;
}

#ifdef _WIN32

struct CompiladorDxil::Datos {
  HMODULE dll = nullptr;
  pD3DCompile fxc = nullptr;  // FXC mode (IniciarFxc): DXBC, shader model 5.1
  IDxcUtils* utils = nullptr;
  IDxcCompiler3* compilador = nullptr;
  IDxcIncludeHandler* includes = nullptr;

  ~Datos() {
    if (includes) includes->Release();
    if (compilador) compilador->Release();
    if (utils) utils->Release();
    // dxcompiler.dll stays loaded: unloading it while DXC's own threads are alive is not safe.
  }
};

CompiladorDxil::CompiladorDxil() = default;
CompiladorDxil::~CompiladorDxil() = default;

bool CompiladorDxil::Iniciar(const wchar_t* dll) {
  datos_ = std::make_unique<Datos>();
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP
  // dxcompiler.dll signs the DXIL through dxil.dll, which it opens with its own LoadLibraryW: in an app that
  // may not find it in the package (Xbox). Loaded from the package first, that call finds it already loaded.
  LoadPackagedLibrary(L"dxil.dll", 0);
  datos_->dll = LoadPackagedLibrary(dll, 0);
#else
  datos_->dll = LoadLibraryW(dll);
#endif
  if (!datos_->dll) {
    error_ = "no se pudo cargar dxcompiler.dll (error " + std::to_string(GetLastError()) + ")";
    datos_.reset();
    return false;
  }
  auto crear = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(datos_->dll, "DxcCreateInstance"));
  if (!crear || FAILED(crear(CLSID_DxcUtils, __uuidof(IDxcUtils), reinterpret_cast<void**>(&datos_->utils))) ||
      FAILED(crear(CLSID_DxcCompiler, __uuidof(IDxcCompiler3), reinterpret_cast<void**>(&datos_->compilador))) ||
      FAILED(datos_->utils->CreateDefaultIncludeHandler(&datos_->includes))) {
    error_ = "dxcompiler.dll no da IDxcUtils/IDxcCompiler3";
    datos_.reset();
    return false;
  }
  return true;
}

bool CompiladorDxil::IniciarFxc(const wchar_t* dll) {
  datos_ = std::make_unique<Datos>();
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP
  datos_->dll = LoadPackagedLibrary(dll, 0);
#else
  datos_->dll = LoadLibraryW(dll);
#endif
  if (!datos_->dll) {
    error_ = "no se pudo cargar d3dcompiler_47.dll (error " + std::to_string(GetLastError()) + ")";
    datos_.reset();
    return false;
  }
  datos_->fxc = reinterpret_cast<pD3DCompile>(GetProcAddress(datos_->dll, "D3DCompile"));
  if (!datos_->fxc) {
    error_ = "d3dcompiler_47.dll no da D3DCompile";
    datos_.reset();
    return false;
  }
  return true;
}

bool CompiladorDxil::dxbc() const { return datos_ && datos_->fxc; }

std::vector<uint8_t> CompiladorDxil::Compilar(const std::string& fuente, bool vertices, uint32_t especializacion) {
  char definicion[64];
  std::snprintf(definicion, sizeof(definicion), "SPIRV_CROSS_CONSTANT_ID_0=%uu", especializacion);
  return CompilarEtapa(fuente, vertices ? 'v' : 'p', definicion);
}

std::vector<uint8_t> CompiladorDxil::CompilarEtapa(std::string_view fuente, char etapa, const char* definicion) {
  std::vector<uint8_t> dxil;
  error_.clear();
  if (!datos_) {
    error_ = "compilador sin iniciar";
    return dxil;
  }
  if (datos_->fxc) {
    // FXC: DXBC, shader model 5.1. Unbounded descriptor tables for the library's texture heaps.
    const char* perfil = etapa == 'v' ? "vs_5_1" : etapa == 'c' ? "cs_5_1" : "ps_5_1";
    std::string nombre, valor;
    D3D_SHADER_MACRO macros[2] = {};
    if (definicion) {
      const std::string_view d(definicion);
      const size_t igual = d.find('=');
      nombre = std::string(d.substr(0, igual));
      valor = igual == std::string_view::npos ? "1" : std::string(d.substr(igual + 1));
      macros[0] = {nombre.c_str(), valor.c_str()};
    }
    ID3DBlob* objeto = nullptr;
    ID3DBlob* errores = nullptr;
    const HRESULT hr = datos_->fxc(fuente.data(), fuente.size(), nullptr, macros, nullptr, "main", perfil,
                                   D3DCOMPILE_OPTIMIZATION_LEVEL3 | D3DCOMPILE_ENABLE_UNBOUNDED_DESCRIPTOR_TABLES, 0,
                                   &objeto, &errores);
    if (errores) {
      if (FAILED(hr) && errores->GetBufferSize()) {
        error_.assign(static_cast<const char*>(errores->GetBufferPointer()), errores->GetBufferSize());
      }
      errores->Release();
    }
    if (SUCCEEDED(hr) && objeto) {
      const auto* p = static_cast<const uint8_t*>(objeto->GetBufferPointer());
      dxil.assign(p, p + objeto->GetBufferSize());
    } else if (error_.empty()) {
      error_ = "FXC rechazo el shader sin mensaje";
    }
    if (objeto) objeto->Release();
    return dxil;
  }
  std::wstring definicion_ancha;
  if (definicion) {
    for (const char* c = definicion; *c; ++c) definicion_ancha.push_back(wchar_t(*c));
  }
  const wchar_t* perfil = etapa == 'v' ? L"vs_6_0" : etapa == 'c' ? L"cs_6_0" : L"ps_6_0";
  std::vector<const wchar_t*> argumentos = {L"-E", L"main", L"-T", perfil, L"-O3", L"-Qstrip_debug",
                                            L"-Qstrip_reflect", L"-Qstrip_rootsignature"};
  if (definicion) {
    argumentos.push_back(L"-D");
    argumentos.push_back(definicion_ancha.c_str());
  }
  DxcBuffer entrada{fuente.data(), fuente.size(), DXC_CP_UTF8};
  IDxcResult* resultado = nullptr;
  HRESULT hr = datos_->compilador->Compile(&entrada, argumentos.data(), UINT32(argumentos.size()), datos_->includes,
                                           __uuidof(IDxcResult), reinterpret_cast<void**>(&resultado));
  if (FAILED(hr) || !resultado) {
    error_ = "IDxcCompiler3::Compile fallo";
    return dxil;
  }
  HRESULT estado = E_FAIL;
  resultado->GetStatus(&estado);
  IDxcBlobUtf8* errores = nullptr;
  if (SUCCEEDED(resultado->GetOutput(DXC_OUT_ERRORS, __uuidof(IDxcBlobUtf8), reinterpret_cast<void**>(&errores),
                                     nullptr)) &&
      errores) {
    if (errores->GetStringLength()) error_.assign(errores->GetStringPointer(), errores->GetStringLength());
    errores->Release();
  }
  if (SUCCEEDED(estado)) {
    IDxcBlob* objeto = nullptr;
    if (SUCCEEDED(resultado->GetOutput(DXC_OUT_OBJECT, __uuidof(IDxcBlob), reinterpret_cast<void**>(&objeto),
                                       nullptr)) &&
        objeto) {
      const auto* p = static_cast<const uint8_t*>(objeto->GetBufferPointer());
      dxil.assign(p, p + objeto->GetBufferSize());
      objeto->Release();
    }
    if (dxil.empty() && error_.empty()) error_ = "DXC no devolvio objeto";
  } else if (error_.empty()) {
    error_ = "DXC rechazo el shader sin mensaje";
  }
  resultado->Release();
  return dxil;
}

#endif  // _WIN32

}  // namespace nfsmw::d3d12
