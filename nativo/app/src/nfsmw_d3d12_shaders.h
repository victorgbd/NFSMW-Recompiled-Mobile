// nfsmw - Direct3D 12 backend: the library's SPIR-V as HLSL, compiled to DXIL.
//
// The D3D12 backend uses the Vulkan library (nfsmw_shaders.nfsp) as it is, with the same run-time variants
// (color writes pruned, early depth test, ConPruebasTempranas...), so the SPIR-V is converted on the device, as
// GLES does: SPIRV-Cross writes HLSL and DXC (dxcompiler.dll) compiles it to DXIL, shader model 6.0. The Xbox One
// in game mode runs D3D12 at feature level 11.0 with shader model 5.1 to 6.4.
//
// Resources. The library reads its textures from descriptor heaps (g_Texture2DDescriptorHeap[i], with the index
// in the shared constants), which D3D12 does natively, so they stay heaps:
//
//   SPIR-V set 0 binding 0  2D textures       t0, space0  (unbounded table)
//   SPIR-V set 1 binding 0  3D textures       t0, space1
//   SPIR-V set 2 binding 0  cube textures     t0, space2
//   SPIR-V set 3 binding 0  samplers          s0, space0
//   SPIR-V set 4 binding 0  VS constants      b0, space0  (root CBV)
//   SPIR-V set 4 binding 1  PS constants      b1
//   SPIR-V set 4 binding 2  shared constants  b2
//
// and every pipeline uses the same root signature (kParametro*).
//
// Orientation. The vertex shaders come with -fvk-invert-y: Vulkan maps NDC y = -1 to framebuffer row 0, D3D to
// y = +1. Flipping y back in the vertex shader (flip_vert_y) gives row 0 = the top in both, so the render
// targets, viewports, scissors, SV_Position and texture rows keep the numbers the Vulkan backend uses. Depth is
// [0, 1] in both.
//
// Independent of D3D12 (except CompiladorDxil, Windows only), so that the whole library can be converted and
// checked on PC (tools/tests/d3d12_shaders_test.cpp).
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nfsmw::d3d12 {

// Root signature: the three constant blocks as root CBVs, then one descriptor table per heap.
inline constexpr uint32_t kParametroVertices = 0;    // b0
inline constexpr uint32_t kParametroPixeles = 1;     // b1
inline constexpr uint32_t kParametroCompartidas = 2; // b2
inline constexpr uint32_t kParametroTex2D = 3;       // t0, space0
inline constexpr uint32_t kParametroTex3D = 4;       // t0, space1
inline constexpr uint32_t kParametroTexCubo = 5;     // t0, space2
inline constexpr uint32_t kParametroSamplers = 6;    // s0, space0
inline constexpr uint32_t kParametros = 7;

struct ShaderHlsl {
  bool ok = false;
  std::string error;
  // Complete source. Its specialization constant is SPIRV_CROSS_CONSTANT_ID_0, 0 unless defined (the compiler
  // gets it as a -D, CompiladorDxil::Compilar).
  std::string fuente;
  // Locations of the stage interface (bit = location): PS inputs, or VS outputs that were kept. Vertex inputs
  // are TEXCOORD<location> in the input layout.
  uint64_t ubicaciones = 0;
  // VS outputs added as zero because the pixel shader reads them and the vertex shader does not write them
  // (included in `ubicaciones`).
  uint64_t rellenas = 0;
  // Vertex inputs (VS only), bit = location.
  uint64_t entradas = 0;
  // Of those, the ones read as integers (int/uint, included in `entradas`) and, among them, the signed ones. The
  // input layout must give them a *_UINT / *_SINT format: a float or normalized format would convert the value.
  uint64_t entradas_enteras = 0;
  uint64_t entradas_con_signo = 0;
  // Which root parameters the shader really reads (bit = kParametro*).
  uint32_t parametros = 0;
};

// `salidas_vs`: locations the pixel shader it is linked with reads (its ShaderHlsl::ubicaciones). D3D12 links the
// stages by signature registers, so the vertex shader outputs exactly those, in location order: the rest become
// private variables, and those it does not write are added as zero (Vulkan leaves them undefined, D3D12 refuses
// the pipeline). Ignored for pixel shaders.
// `sm51`: HLSL for shader model 5.1 (FXC, CompiladorDxil::IniciarFxc) instead of 6.0.
ShaderHlsl ConvertirAHlsl(std::span<const uint32_t> spirv, bool vertices, uint64_t salidas_vs = ~uint64_t(0),
                          bool sm51 = false);

#ifdef _WIN32
// dxcompiler.dll (and dxil.dll, which signs the DXIL) loaded at run time: LoadPackagedLibrary in a UWP package,
// LoadLibrary otherwise. Not thread-safe: one per thread.
class CompiladorDxil {
 public:
  CompiladorDxil();
  ~CompiladorDxil();
  CompiladorDxil(const CompiladorDxil&) = delete;
  CompiladorDxil& operator=(const CompiladorDxil&) = delete;

  // false if dxcompiler.dll could not be loaded; the reason in error().
  bool Iniciar(const wchar_t* dll = L"dxcompiler.dll");
  // DXBC for shader model 5.1 with FXC (D3DCompile) instead: the Xbox One in UWP reports shader model 5.1 at
  // most, and its driver refuses DXIL (CreateComputePipelineState gives E_FAIL even with signed DXIL).
  bool IniciarFxc(const wchar_t* dll = L"d3dcompiler_47.dll");
  bool dxbc() const;
  // DXIL (or DXBC) of `fuente` with the specialization constant set to `especializacion`. Empty on failure, with
  // the compiler's messages in error().
  std::vector<uint8_t> Compilar(const std::string& fuente, bool vertices, uint32_t especializacion);
  // Any stage: 'v', 'p' or 'c'; `definicion` is "NAME=VALUE" or null.
  std::vector<uint8_t> CompilarEtapa(std::string_view fuente, char etapa, const char* definicion);
  const std::string& error() const { return error_; }

 private:
  struct Datos;
  std::unique_ptr<Datos> datos_;
  std::string error_;
};
#endif

}  // namespace nfsmw::d3d12
