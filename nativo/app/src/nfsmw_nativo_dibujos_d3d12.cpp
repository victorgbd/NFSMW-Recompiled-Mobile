// nfsmw - native renderer, parts C3-C6 on Direct3D 12 (see the header).
//
// One draw, in the order of DibujosGlesImpl::Dibujar (nfsmw_nativo_dibujos_gles.cpp), which follows Vulkan's:
//   1. primitive type, render targets and the reasons to reject or skip it, read from the same registers;
//   2. indices (rebased to the first vertex on the CPU, or straight from the guest with a negative base vertex)
//      and vertex ranges; triangle fans, which D3D12 does not have, become lists;
//   3. the vertex input of the patched VS (CalcularEntrada, with DXGI formats);
//   4. textures and samplers of the PS registers, and the shared constants. The library reads its textures from
//      descriptor heaps, with the index in the shared constants (words 0-47: 2D, 3D and cube by register; 48-63:
//      sampler): each draw gets a small table in the visible ring, the empty texture of each dimension in its first
//      three slots and then the draw's textures, and each dimension's root table starts at its empty texture, so
//      an index left at 0 samples the empty texture of the dimension the shader expects;
//   5. vertices, indices and the three constant blocks into the upload pool of the submission;
//   6. the program (VS and PS of the library as DXIL, the VS keeping only the outputs the PS reads) and the
//      pipeline state object of the fixed-function state;
//   7. the draw.
// Orientation: the HLSL vertex shaders flip y back (nfsmw_d3d12_shaders.h), so NDC, viewports, scissors and the
// winding keep the numbers of the Vulkan backend; a negative viewport height becomes a flip in the NDC, as in GLES.

#include "nfsmw_nativo_dibujos_d3d12.h"

#include "nfsmw_carga.h"  // NombrarHiloActual
#include "nfsmw_d3d12_contexto.h"
#include "nfsmw_d3d12_shaders.h"
#include "nfsmw_nativo_shaders.h"
#include "nfsmw_nativo_texturas_comun.h"
#include "nfsmw_reflejo_demanda.h"
#include "nfsmw_shader_library.h"

#include <rex/cvar.h>
#include <rex/graphics/registers.h>
#include <rex/graphics/xenos.h>
#include <rex/logging.h>
#include <rex/system/xmemory.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#if defined(__SSE4_1__)
#include <smmintrin.h>
#endif

// See nfsmw_shader_library.cpp: xxHash with memcpy reads.
#undef XXH_FORCE_MEMORY_ACCESS
#define XXH_FORCE_MEMORY_ACCESS 0
#define XXH_INLINE_ALL
#include <xxhash.h>

REXCVAR_DECLARE(bool, nfsmw_nativo_sin_desenfoque);
REXCVAR_DECLARE(bool, nfsmw_nativo_mipmaps);
REXCVAR_DECLARE(bool, nfsmw_nativo_pcf_barato);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_anisotropico);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_sombras_sesgo_pendiente);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_sombras_sesgo_constante);
REXCVAR_DECLARE(int32_t, nfsmw_nativo_texturas_mb_max);
REXCVAR_DECLARE(bool, nfsmw_nativo_dedupe_vertices);
REXCVAR_DECLARE(bool, nfsmw_sombras_sin_vegetacion);
REXCVAR_DECLARE(bool, nfsmw_nativo_saltar_invisibles);
REXCVAR_DECLARE(bool, nfsmw_nativo_z_temprana);

/*
 * Vertex copies on worker threads.
 *
 * Measured on the One (07/12, "C6 etapas"): of ~11 us per recorded draw on the ring thread, the "subidas" stage
 * (vertex copy with byte swap, rebased indices, constants) took 3.7-4.8 and the D3D12 calls only 1.1. The vertex
 * copy is the part that can leave the thread: its source is guest memory the game does not rewrite until the GPU
 * has read it, and its destination is upload memory nobody reads until the list is submitted. The ring thread
 * reserves the space and records the draw as before; the bytes are copied by these threads.
 *
 * Every queued copy is done before (1) each submission (ContextoD3D12::AntesDeEnviar) and (2) the read pointer
 * goes back to the game (EsperarSubidas, nfsmw_nativo_sistema.cpp), the same two points as the Vulkan copy thread
 * (nfsmw_nativo_subidas_hilo). While waiting, the ring thread copies the batches nobody has taken yet.
 * The game gets 6 cores on the One and in a race uses ~3.5: these threads take from the free ones.
 */
REXCVAR_DEFINE_INT32(nfsmw_nativo_d3d12_copias_hilos, 2, "NFSMW",
                     "Renderizador nativo D3D12 (07/12): hilos que copian los vertices al bufer de subida mientras "
                     "el hilo del anillo sigue grabando. 0 = las copia el anillo, como antes")
    .range(0, 4)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_INT32(nfsmw_nativo_d3d12_copias_minimo, 512, "NFSMW",
                     "Renderizador nativo D3D12: las copias de vertices mas pequenas que esto (bytes) las hace el hilo "
                     "del anillo en el acto, porque encolarlas cuesta lo mismo (nfsmw_nativo_d3d12_copias_hilos)")
    .range(0, 1 << 20)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace nfsmw::nativo {

// Incremented by the ring at every WAIT_REG_MEM (nfsmw_nativo_dibujos.cpp): there the vertex deduplication forgets
// what it recorded, as in Vulkan.
extern std::atomic<uint32_t> g_sincronizaciones_anillo;

namespace {

namespace gr = rex::graphics;
namespace xenos = rex::graphics::xenos;
namespace d3d12 = nfsmw::d3d12;
using Microsoft::WRL::ComPtr;

constexpr uint32_t kRegConstantesVs = 0x4000;
constexpr uint32_t kRegConstantesPs = 0x4400;
constexpr uint32_t kRegFetch = 0x4800;
constexpr uint32_t kRegBooleanos = 0x4900;
constexpr uint32_t kPalabrasCompartidas = 122;
constexpr uint32_t kPalabraInvTamano = 90;
constexpr uint32_t kBytesVs = 256 * 16;
constexpr uint32_t kBytesPs = 224 * 16;
// 31 float4 as the HLSL declares (AgrandarCompartidas in nfsmw_d3d12_shaders.cpp), rounded up to 256.
constexpr uint32_t kBytesCompartidas = 512;
constexpr uint32_t kMaxVerticesPorDibujo = uint32_t(1) << 20;
constexpr uint64_t kMemoriaFisica = 0x20000000;
// Stage stopwatch (the "C6 etapas" line, as in Vulkan): 1 in this many draws reads the clock at every stage
// boundary. A power of 2. On the One every clock read is a QueryPerformanceCounter, so not on every draw.
constexpr uint32_t kCronometroCada = 16;
// Stages of Dibujar, in order. The system prints as many as kEtapasD3D12.
constexpr uint32_t kEtapasD3D12 = 8;
static_assert(kEtapasD3D12 <= kEtapasDibujo);
constexpr const char* kNombresEtapasD3D12[kEtapasD3D12] = {
    "estado y entrada",      // up to EntradaDe: primitive, shaders, vertex input layout
    "indices",               // render targets, depth bias, indices read and rebased, vertex sources
    "texturas",              // PrepararTextura of each sampler (lookup, upload, transition)
    "tabla de descriptores", // CopyDescriptors of the draw's table (or the previous one reused)
    "destinos y encuadre",   // DestinoColor/Profundidad, CalcularEncuadre, shared constants
    "programa y pipeline",   // ProgramaDe + PsoDe
    "subidas",               // vertex copy with byte swap, rebased indices, constants
    "llamadas D3D12",        // transitions and the command list calls, ending in the Draw
};
// Specialization bits of shader_common.h (the same as nfsmw_nativo_dibujos.cpp).
constexpr uint32_t kSpecInvTamanoTex = uint32_t(1) << 9;
constexpr uint32_t kSpecPcfBarato = uint32_t(1) << 15;
constexpr uint32_t kSpecFuncionAlfaDesplazamiento = 16;
constexpr uint32_t kSpecSinDesenfoque = uint32_t(1) << 19;
constexpr uint64_t kHuellaComposicion = 0x19C0C358044A29BFull;  // p_000139, the race VisualTreatment
constexpr uint64_t kHuellaBrightPass = 0xE849A9F6D3323B87ull;   // p_000094 (no early Z, as in Vulkan)
// Program variants: early depth test.
constexpr uint32_t kVarianteZTemprana = 0x1;
// Input slot of the zero stream: inputs the vertex shader declares and the fetches do not give (D3D12 refuses a
// pipeline whose input layout lacks one; Vulkan leaves them undefined).
constexpr uint32_t kRanuraVacia = 16;
// Descriptor table of a draw: the three empty textures, then up to 16 registers.
constexpr uint32_t kVaciasEnTabla = 3;

constexpr DXGI_FORMAT kFormatoColor = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT kVistaProfundidad = DXGI_FORMAT_D24_UNORM_S8_UINT;
constexpr DXGI_FORMAT kLecturaProfundidad = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
constexpr D3D12_RESOURCE_STATES kEstadoLectura = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
constexpr const char kSemantica[] = "TEXCOORD";

// One guest vertex binding into the upload buffer, as host words with the fetch constant's byte order
// (CopiarVertices in nfsmw_nativo_dibujos.cpp).
void CopiarPalabras(const uint8_t* origen, uint8_t* destino, uint32_t palabras, xenos::Endian orden) {
  if (orden == xenos::Endian::kNone) {
    std::memcpy(destino, origen, size_t(palabras) * 4);
    return;
  }
  if (orden == xenos::Endian::k8in32) {
    for (uint32_t i = 0; i < palabras; ++i) {
      uint32_t v;
      std::memcpy(&v, origen + size_t(i) * 4, 4);
      v = std::byteswap(v);
      std::memcpy(destino + size_t(i) * 4, &v, 4);
    }
    return;
  }
  for (uint32_t i = 0; i < palabras; ++i) {
    uint32_t v;
    std::memcpy(&v, origen + size_t(i) * 4, 4);
    v = xenos::GpuSwap(v, orden);
    std::memcpy(destino + size_t(i) * 4, &v, 4);
  }
}

// The vertex copies of a submission (nfsmw_nativo_dedupe_vertices): guest range -> upload address. Open addressing
// in a fixed table, emptied in O(1) with a generation number: it is looked up for every vertex binding of every
// draw (~2,500 draws per frame) and emptied at every submission. std::unordered_map cost a bucket and a node per
// lookup (two dependent cache misses) and walked all its nodes to empty itself. When it is three quarters full,
// new copies are no longer recorded (they are just not reused: same result, more bytes uploaded).
class TablaCopias {
 public:
  TablaCopias() : ranuras_(kRanuras) {}
  void Vaciar() {
    usadas_ = 0;
    if (++generacion_ == 0) {  // after 2^32 submissions: the old marks could look current
      for (Ranura& r : ranuras_) r.generacion = 0;
      generacion_ = 1;
    }
  }
  D3D12_GPU_VIRTUAL_ADDRESS Buscar(uint64_t clave) const {
    for (uint32_t i = Inicio(clave);; i = (i + 1) & (kRanuras - 1)) {
      const Ranura& r = ranuras_[i];
      if (r.generacion != generacion_) return 0;
      if (r.clave == clave) return r.gpu;
    }
  }
  void Poner(uint64_t clave, D3D12_GPU_VIRTUAL_ADDRESS gpu) {
    if (usadas_ >= kRanuras / 4 * 3) return;
    for (uint32_t i = Inicio(clave);; i = (i + 1) & (kRanuras - 1)) {
      Ranura& r = ranuras_[i];
      if (r.generacion != generacion_) {
        r = {clave, gpu, generacion_};
        ++usadas_;
        return;
      }
      if (r.clave == clave) {
        r.gpu = gpu;
        return;
      }
    }
  }

 private:
  static constexpr uint32_t kRanuras = 8192;  // a power of 2
  struct Ranura {
    uint64_t clave = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    uint32_t generacion = 0;
  };
  static uint32_t Inicio(uint64_t clave) { return uint32_t((clave * 0x9E3779B97F4A7C15ull) >> 51); }  // 13 bits
  std::vector<Ranura> ranuras_;
  uint32_t generacion_ = 1;
  uint32_t usadas_ = 0;
};
static_assert(8192 == (1u << 13), "Inicio da 13 bits");

// 16-bit indices, byte-swapped or not, with their minimum and maximum. Eight at a time with SSE4.1 (the Jaguar
// has it): one 16-byte load, the byte swap with pshufb, one 16-byte store into the upload buffer and pminuw/pmaxuw.
// Not inlined: inlined into Dibujar, the compiler's own vectorization of the loop took 256-bit registers that had
// to be saved and restored around it on every draw.
[[gnu::noinline]] void IndicesDe16(const uint8_t* datos, uint32_t cuenta, uint16_t* salida, bool girar,
                                   uint32_t& minimo, uint32_t& maximo) {
  uint32_t mn = 0xFFFF, mx = 0;
  uint32_t i = 0;
#if defined(__SSE4_1__)
  if (cuenta >= 8) {
    const __m128i vuelta = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
    __m128i vmn = _mm_set1_epi16(-1);
    __m128i vmx = _mm_setzero_si128();
    if (girar) {
      for (; i + 8 <= cuenta; i += 8) {
        __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(datos + size_t(i) * 2));
        v = _mm_shuffle_epi8(v, vuelta);
        _mm_storeu_si128(reinterpret_cast<__m128i*>(salida + i), v);
        vmn = _mm_min_epu16(vmn, v);
        vmx = _mm_max_epu16(vmx, v);
      }
    } else {
      for (; i + 8 <= cuenta; i += 8) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(datos + size_t(i) * 2));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(salida + i), v);
        vmn = _mm_min_epu16(vmn, v);
        vmx = _mm_max_epu16(vmx, v);
      }
    }
    // phminposuw gives the minimum of the eight lanes; the maximum is the complement of the minimum of the
    // complements.
    mn = uint32_t(_mm_extract_epi16(_mm_minpos_epu16(vmn), 0));
    mx = 0xFFFFu - uint32_t(_mm_extract_epi16(_mm_minpos_epu16(_mm_xor_si128(vmx, _mm_set1_epi16(-1))), 0));
  }
#endif
  // The tail (fewer than eight with SSE4.1): vectorized by the compiler, it saved ten xmm registers on every call.
#if defined(__clang__)
#pragma clang loop vectorize(disable) interleave(disable) unroll(disable)
#endif
  for (; i < cuenta; ++i) {
    uint16_t v;
    std::memcpy(&v, datos + size_t(i) * 2, 2);
    if (girar) {
      v = std::byteswap(v);
    }
    salida[i] = v;
    mn = std::min<uint32_t>(mn, v);
    mx = std::max<uint32_t>(mx, v);
  }
  minimo = mn;
  maximo = mx;
}

// --- Vertex input ----------------------------------------------------------------------------------------------

// How the vertex shader must read an input whose format D3D12 cannot give as the float it declares.
enum : uint8_t {
  kConvNinguna = 0,
  kConvUint,            // USCALED: read as uint, converted to float by the assignment
  kConvSint,            // SSCALED
  kConvSnorm1010102,    // 2_10_10_10 signed normalized: no DXGI format, read as R10G10B10A2_UINT
  kConvSscaled1010102,  // 2_10_10_10 signed scaled
};

struct FormatoAtributoD3D12 {
  DXGI_FORMAT formato = DXGI_FORMAT_UNKNOWN;
  uint8_t conversion = kConvNinguna;
};

// The vertex formats of FormatoAtributo (nfsmw_nativo_dibujos.cpp) in DXGI terms. `entrada_entera`: the shader
// input is uint4 (BLENDINDICES); `entero`: the fetch asks for integers without normalizing (USCALED/SSCALED,
// which DXGI does not have: read as integers and converted in the shader).
bool FormatoAtributoDxgi(uint32_t formato, bool entrada_entera, bool con_signo, bool entero, FormatoAtributoD3D12& f,
                         bool& r11g11b10) {
  r11g11b10 = false;
  f = FormatoAtributoD3D12{};
  const uint8_t escalado = entrada_entera || !entero ? kConvNinguna : con_signo ? kConvSint : kConvUint;
  const bool como_entero = entrada_entera || entero;
  switch (formato) {
    case 6:  // k_8_8_8_8
      f.formato = como_entero ? (con_signo ? DXGI_FORMAT_R8G8B8A8_SINT : DXGI_FORMAT_R8G8B8A8_UINT)
                              : (con_signo ? DXGI_FORMAT_R8G8B8A8_SNORM : DXGI_FORMAT_R8G8B8A8_UNORM);
      f.conversion = escalado;
      return true;
    case 7:  // k_2_10_10_10
      if (entrada_entera) return false;
      if (!con_signo) {
        f.formato = entero ? DXGI_FORMAT_R10G10B10A2_UINT : DXGI_FORMAT_R10G10B10A2_UNORM;
        f.conversion = entero ? kConvUint : kConvNinguna;
      } else {
        f.formato = DXGI_FORMAT_R10G10B10A2_UINT;
        f.conversion = entero ? kConvSscaled1010102 : kConvSnorm1010102;
      }
      return true;
    case 16:  // k_10_11_11: packed normal decoded by the shader itself
      if (!entrada_entera) return false;
      r11g11b10 = true;
      f.formato = DXGI_FORMAT_R32_UINT;
      return true;
    case 25:  // k_16_16
      f.formato = como_entero ? (con_signo ? DXGI_FORMAT_R16G16_SINT : DXGI_FORMAT_R16G16_UINT)
                              : (con_signo ? DXGI_FORMAT_R16G16_SNORM : DXGI_FORMAT_R16G16_UNORM);
      f.conversion = escalado;
      return true;
    case 26:  // k_16_16_16_16
      f.formato = como_entero ? (con_signo ? DXGI_FORMAT_R16G16B16A16_SINT : DXGI_FORMAT_R16G16B16A16_UINT)
                              : (con_signo ? DXGI_FORMAT_R16G16B16A16_SNORM : DXGI_FORMAT_R16G16B16A16_UNORM);
      f.conversion = escalado;
      return true;
    case 31:  // k_16_16_FLOAT
    case 32:  // k_16_16_16_16_FLOAT
      if (entrada_entera) return false;
      f.formato = formato == 31 ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT;
      return true;
    case 33:  // k_32
    case 34:  // k_32_32
    case 35:  // k_32_32_32_32
      if (!entrada_entera) return false;
      f.formato = formato == 33   ? (con_signo ? DXGI_FORMAT_R32_SINT : DXGI_FORMAT_R32_UINT)
                  : formato == 34 ? (con_signo ? DXGI_FORMAT_R32G32_SINT : DXGI_FORMAT_R32G32_UINT)
                                  : (con_signo ? DXGI_FORMAT_R32G32B32A32_SINT : DXGI_FORMAT_R32G32B32A32_UINT);
      return true;
    // Floats: a uint4 input reinterprets the bits (asfloat in the shader).
    case 36:  // k_32_FLOAT
      f.formato = entrada_entera ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R32_FLOAT;
      return true;
    case 37:  // k_32_32_FLOAT
      f.formato = entrada_entera ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32_FLOAT;
      return true;
    case 57:  // k_32_32_32_FLOAT
      f.formato = entrada_entera ? DXGI_FORMAT_R32G32B32_UINT : DXGI_FORMAT_R32G32B32_FLOAT;
      return true;
    case 38:  // k_32_32_32_32_FLOAT
      f.formato = entrada_entera ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT;
      return true;
    default:
      return false;
  }
}

/*
 * The vertex shader reads the inputs with a conversion (kConv*) as integers: in SPIRV_Cross_Input their member
 * `    float4 in_var_X : TEXCOORD<n>;` becomes uint4/int4 (main copies it into the float global, which converts
 * it), and the 2_10_10_10 signed ones go through a function that sign-extends them. False if the source does not
 * have the expected shape; an input the shader does not declare needs nothing.
 */
bool ConvertirEntradas(std::string& fuente, const std::array<uint8_t, 16>& conversiones) {
  if (std::all_of(conversiones.begin(), conversiones.end(), [](uint8_t c) { return c == kConvNinguna; })) {
    return true;
  }
  const size_t estructura = fuente.find("struct SPIRV_Cross_Input\n{\n");
  if (estructura == std::string::npos) {
    return true;  // no vertex inputs at all
  }
  bool funciones = false;
  for (uint32_t ubicacion = 0; ubicacion < 16; ++ubicacion) {
    const uint8_t conversion = conversiones[ubicacion];
    if (conversion == kConvNinguna) continue;
    const size_t fin = fuente.find("\n};\n", estructura);
    const std::string semantica = " : TEXCOORD" + std::to_string(ubicacion) + ";\n";
    const size_t s = fuente.find(semantica, estructura);
    if (s == std::string::npos || s > fin) continue;
    const size_t inicio = fuente.rfind('\n', s) + 1;
    const std::string declaracion = fuente.substr(inicio, s - inicio);  // "    float4 in_var_X"
    const size_t tipo = declaracion.find_first_not_of(' ');
    const size_t espacio = declaracion.find(' ', tipo);
    if (tipo == std::string::npos || espacio == std::string::npos ||
        declaracion.compare(tipo, 5, "float") != 0) {
      return false;
    }
    const std::string nombre = declaracion.substr(declaracion.rfind(' ') + 1);
    const std::string ancho = declaracion.substr(tipo + 5, espacio - tipo - 5);  // "4", "3", ""
    const bool de_1010102 = conversion == kConvSnorm1010102 || conversion == kConvSscaled1010102;
    const std::string nuevo = de_1010102 ? "uint4" : (conversion == kConvSint ? "int" : "uint") + ancho;
    fuente.replace(inicio + tipo, espacio - tipo, nuevo);
    if (de_1010102) {
      const std::string copia = "    " + nombre + " = stage_input." + nombre + ";\n";
      const size_t c = fuente.find(copia);
      if (c == std::string::npos) return false;
      fuente.replace(c, copia.size(),
                     "    " + nombre + " = " +
                         (conversion == kConvSnorm1010102 ? "nfsmw_snorm1010102" : "nfsmw_sscaled1010102") +
                         "(stage_input." + nombre + ");\n");
      funciones = true;
    }
  }
  if (funciones) {
    fuente.insert(estructura,
                  "float4 nfsmw_sscaled1010102(uint4 v)\n{\n    int4 s = int4(v);\n    s.xyz = (s.xyz << 22) >> 22;\n"
                  "    s.w = (s.w << 30) >> 30;\n    return float4(s);\n}\n\n"
                  "float4 nfsmw_snorm1010102(uint4 v)\n{\n"
                  "    return max(nfsmw_sscaled1010102(v) / float4(511.0, 511.0, 511.0, 1.0), -1.0.xxxx);\n}\n\n");
  }
  return true;
}

// The pixel shader with [earlydepthstencil] (nfsmw_nativo_z_temprana). False if main is not found.
bool ConZTemprana(std::string& fuente) {
  if (fuente.find("[earlydepthstencil]") != std::string::npos) {
    return true;
  }
  size_t m = fuente.find("\nSPIRV_Cross_Output main(");
  if (m == std::string::npos) m = fuente.find("\nvoid main(");
  if (m == std::string::npos) return false;
  fuente.insert(m + 1, "[earlydepthstencil]\n");
  return true;
}

struct AtributoD3D12 {
  uint32_t ubicacion = 0;
  uint32_t enlace = 0;
  uint32_t offset = 0;
  FormatoAtributoD3D12 formato;
};

struct EnlaceD3D12 {
  uint32_t ranura = 0;   // vertex fetch constant (0-95)
  uint32_t zancada = 0;  // bytes
};

struct EntradaD3D12 {
  std::vector<AtributoD3D12> atributos;
  std::vector<EnlaceD3D12> enlaces;
  std::array<uint32_t, 16> remapeos{};  // g_InputRemap by location
  std::array<uint8_t, 16> conversiones{};
  uint32_t especializacion = 0;
};

// --- Fixed-function tables -------------------------------------------------------------------------------------

// The compare functions of Xenos are numbered as Vulkan's; D3D12 starts at NEVER = 1.
D3D12_COMPARISON_FUNC Comparacion(uint32_t c) { return D3D12_COMPARISON_FUNC(D3D12_COMPARISON_FUNC_NEVER + (c & 7)); }

// xenos::StencilOp, in VkStencilOp order.
constexpr D3D12_STENCIL_OP kOperacionesEstencil[8] = {
    D3D12_STENCIL_OP_KEEP,     D3D12_STENCIL_OP_ZERO,     D3D12_STENCIL_OP_REPLACE, D3D12_STENCIL_OP_INCR_SAT,
    D3D12_STENCIL_OP_DECR_SAT, D3D12_STENCIL_OP_INVERT,   D3D12_STENCIL_OP_INCR,    D3D12_STENCIL_OP_DECR};

// The blend factors of RellenarEstadoFijo (kFactores). The constant alpha ones use the blend factor, which is
// then (a, a, a, a) if no target uses the constant color (Factor below).
constexpr D3D12_BLEND kFactores[17] = {
    D3D12_BLEND_ZERO,         D3D12_BLEND_ONE,          D3D12_BLEND_ZERO,           D3D12_BLEND_ZERO,
    D3D12_BLEND_SRC_COLOR,    D3D12_BLEND_INV_SRC_COLOR, D3D12_BLEND_SRC_ALPHA,     D3D12_BLEND_INV_SRC_ALPHA,
    D3D12_BLEND_DEST_COLOR,   D3D12_BLEND_INV_DEST_COLOR, D3D12_BLEND_DEST_ALPHA,   D3D12_BLEND_INV_DEST_ALPHA,
    D3D12_BLEND_BLEND_FACTOR, D3D12_BLEND_INV_BLEND_FACTOR, D3D12_BLEND_BLEND_FACTOR, D3D12_BLEND_INV_BLEND_FACTOR,
    D3D12_BLEND_SRC_ALPHA_SAT};

D3D12_BLEND Factor(uint32_t f, bool alfa) {
  const D3D12_BLEND b = f < 17 ? kFactores[f] : D3D12_BLEND_ZERO;
  if (!alfa) return b;
  // The alpha blend does not take color factors: the alpha of the same source is the same value there.
  switch (b) {
    case D3D12_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
    case D3D12_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
    case D3D12_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
    case D3D12_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
    case D3D12_BLEND_SRC_ALPHA_SAT: return D3D12_BLEND_ONE;  // min(As, 1 - Ad) applies to RGB only
    default: return b;
  }
}

D3D12_BLEND_OP Operacion(uint32_t op) {
  switch (op) {
    case 1: return D3D12_BLEND_OP_SUBTRACT;
    case 2: return D3D12_BLEND_OP_MIN;
    case 3: return D3D12_BLEND_OP_MAX;
    case 4: return D3D12_BLEND_OP_REV_SUBTRACT;
    default: return D3D12_BLEND_OP_ADD;
  }
}

// Everything a pipeline state object depends on besides its program (all 4-byte fields: hashed as bytes).
struct ClavePso {
  uint64_t programa = 0;
  uint32_t mezcla[4] = {};    // RB_BLENDCONTROLn of the targets present
  uint32_t mascaras = 0;
  uint32_t presentes = 0;     // color targets (bits 0-3), depth (bit 4)
  uint32_t profundidad = 0;   // RB_DEPTHCONTROL, 0 without a depth target
  uint32_t estencil = 0;      // front read mask | write mask << 8
  uint32_t rasterizado = 0;   // cull (bits 0-1), front face (bit 2)
  int32_t sesgo_constante = 0;
  float sesgo_pendiente = 0.0f;
  uint32_t topologia = 0;     // D3D12_PRIMITIVE_TOPOLOGY_TYPE | strip cut << 8
};
static_assert(sizeof(ClavePso) == 56);

// --- Programs and textures -------------------------------------------------------------------------------------

struct ProgramaD3D12 {
  bool fallido = true;
  uint64_t id = 0;
  // Stable across sessions (the shaders and the input layout): what names its pipelines in the library.
  uint64_t huella = 0;
  const std::vector<uint8_t>* vs = nullptr;
  const std::vector<uint8_t>* ps = nullptr;  // null: depth only
  std::vector<D3D12_INPUT_ELEMENT_DESC> elementos;
  bool usa_vacia = false;
};

struct TexturaD3D12 {
  ComPtr<ID3D12Resource> recurso;
  D3D12_RESOURCE_STATES estado = D3D12_RESOURCE_STATE_COPY_DEST;
  DXGI_FORMAT formato = DXGI_FORMAT_UNKNOWN;
  uint32_t dimension = 0;  // 0 2D, 1 3D, 2 cube (the descriptor heap that samples it)
  uint32_t ancho = 0;      // host size (what 1/size reports)
  uint32_t alto = 0;
  uint32_t niveles = 1;
  bool preparada = false;
  uint64_t huella = 0;      // XXH3 of the guest bytes of base and mips
  uint64_t siguiente = 0;   // frame of the next check
  uint32_t intervalo = 1;   // frames between checks: 1 to 32
  uint64_t fotograma = UINT64_MAX;
  uint64_t bytes = 0;
  uint64_t ultimo_uso = 0;
  std::vector<std::pair<uint32_t, D3D12_CPU_DESCRIPTOR_HANDLE>> vistas;  // SRVs by swizzle
};

// The texture a register samples in this draw.
struct TexturaDeRegistro {
  D3D12_CPU_DESCRIPTOR_HANDLE vista = {};
  uint32_t dimension = 0;
  uint32_t muestreador = 0;
  uint32_t ancho = 0;
  uint32_t alto = 0;
};

// The swizzle of MapeoComponentes packed as 4 x 3 bits: 0-3 a host channel, 4 zero, 5 one. The same numbers as
// D3D12's component mapping (FROM_MEMORY_COMPONENT_0-3, FORCE_VALUE_0, FORCE_VALUE_1).
uint32_t Swizzle(uint32_t swizzle_guest, uint16_t swizzle_host) {
  uint32_t r = 0;
  for (uint32_t i = 0; i < 4; ++i) {
    const uint32_t valor = (swizzle_guest >> (i * 3)) & 0x7;
    const uint32_t c = valor <= 3 ? (swizzle_host >> (valor * 3)) & 0x7 : valor == 4 ? 4 : 5;
    r |= c << (i * 3);
  }
  return r;
}

UINT Mapeo(uint32_t swizzle) {
  return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(swizzle & 7, (swizzle >> 3) & 7, (swizzle >> 6) & 7,
                                                 (swizzle >> 9) & 7);
}

DXGI_FORMAT FormatoDxgi(ClaseTextura clase) {
  switch (clase) {
    case ClaseTextura::kR8: return DXGI_FORMAT_R8_UNORM;
    case ClaseTextura::kRG8: return DXGI_FORMAT_R8G8_UNORM;
    case ClaseTextura::kRGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case ClaseTextura::kRGB10A2: return DXGI_FORMAT_R10G10B10A2_UNORM;
    case ClaseTextura::kR16: return DXGI_FORMAT_R16_UNORM;
    case ClaseTextura::kRG16: return DXGI_FORMAT_R16G16_UNORM;
    case ClaseTextura::kRGBA16: return DXGI_FORMAT_R16G16B16A16_UNORM;
    case ClaseTextura::kR16F: return DXGI_FORMAT_R16_FLOAT;
    case ClaseTextura::kRG16F: return DXGI_FORMAT_R16G16_FLOAT;
    case ClaseTextura::kRGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case ClaseTextura::kR32F: return DXGI_FORMAT_R32_FLOAT;
    case ClaseTextura::kRG32F: return DXGI_FORMAT_R32G32_FLOAT;
    case ClaseTextura::kRGBA32F: return DXGI_FORMAT_R32G32B32A32_FLOAT;
    // BC as it is: every D3D12 GPU samples BC1-5 (feature level 11.0), the Xbox One included.
    case ClaseTextura::kBC1: return DXGI_FORMAT_BC1_UNORM;
    case ClaseTextura::kBC2: return DXGI_FORMAT_BC2_UNORM;
    case ClaseTextura::kBC3: return DXGI_FORMAT_BC3_UNORM;
    case ClaseTextura::kBC4: return DXGI_FORMAT_BC4_UNORM;
    case ClaseTextura::kBC5: return DXGI_FORMAT_BC5_UNORM;
  }
  return DXGI_FORMAT_R8G8B8A8_UNORM;
}

// One vertex binding to copy into upload memory (CopiarPalabras), on a worker or on the ring thread.
struct TrabajoCopiaD3D12 {
  const uint8_t* origen;
  uint8_t* destino;
  uint32_t palabras;
  xenos::Endian orden;
};

// Bytes per batch handed to the workers: one wake-up every ~64 KB (a race copies ~4-6 MB per frame).
constexpr uint32_t kBytesPorLote = 64 * 1024;

// The workers of nfsmw_nativo_d3d12_copias_hilos. One producer (the ring thread: Encolar, Esperar) and N workers.
class CopiasEnHilos {
 public:
  ~CopiasEnHilos() { Parar(); }

  void Arrancar(uint32_t hilos) {
    for (uint32_t i = 0; i < hilos; ++i) {
      try {
        hilos_.emplace_back([this, i] { Bucle(i); });
      } catch (const std::exception& e) {
        REXLOG_ERROR("[nativo] C6 D3D12: no se pudo crear el hilo de copias {} ({})", i, e.what());
        break;
      }
    }
  }
  bool Activos() const { return !hilos_.empty(); }

  void Encolar(const TrabajoCopiaD3D12& t) {
    lote_.push_back(t);
    bytes_lote_ += t.palabras * 4;
    ++encoladas_;
    if (bytes_lote_ >= kBytesPorLote) {
      Publicar();
    }
  }

  // Every queued copy done. The ring thread copies the batches no worker has taken, then waits for the ones in
  // progress.
  void Esperar() {
    Publicar();
    if (pendientes_.load(std::memory_order_acquire) == 0) {
      return;
    }
    const auto inicio = std::chrono::steady_clock::now();
    for (;;) {
      std::vector<TrabajoCopiaD3D12> lote;
      {
        std::lock_guard<std::mutex> g(m_);
        if (cola_.empty()) {
          break;
        }
        lote = std::move(cola_.front());
        cola_.pop_front();
      }
      bytes_anillo_ += Copiar(lote);
      Terminar(std::move(lote));
    }
    {
      std::unique_lock<std::mutex> lk(m_);
      hecho_.wait(lk, [&] { return pendientes_.load(std::memory_order_relaxed) == 0; });
    }
    ++esperas_;
    ns_esperando_ += uint64_t(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - inicio).count());
  }

  // For the report (ring thread). Bytes copied by the workers, and by the ring while waiting.
  uint64_t encoladas() const { return encoladas_; }
  uint64_t bytes_hilos() const { return bytes_hilos_.load(std::memory_order_relaxed); }
  uint64_t bytes_anillo() const { return bytes_anillo_; }
  uint64_t esperas() const { return esperas_; }
  uint64_t ns_esperando() const { return ns_esperando_; }

 private:
  static uint64_t Copiar(const std::vector<TrabajoCopiaD3D12>& lote) {
    uint64_t bytes = 0;
    for (const TrabajoCopiaD3D12& t : lote) {
      CopiarPalabras(t.origen, t.destino, t.palabras, t.orden);
      bytes += uint64_t(t.palabras) * 4;
    }
    return bytes;
  }

  void Publicar() {
    if (lote_.empty()) {
      return;
    }
    {
      std::lock_guard<std::mutex> g(m_);
      cola_.push_back(std::move(lote_));
      pendientes_.fetch_add(1, std::memory_order_relaxed);
      if (!libres_.empty()) {
        lote_ = std::move(libres_.back());
        libres_.pop_back();
      }
    }
    lote_.clear();
    bytes_lote_ = 0;
    trabajo_.notify_one();
  }

  void Terminar(std::vector<TrabajoCopiaD3D12>&& lote) {
    lote.clear();
    bool ultimo;
    {
      std::lock_guard<std::mutex> g(m_);
      libres_.push_back(std::move(lote));
      ultimo = pendientes_.fetch_sub(1, std::memory_order_release) == 1;
    }
    if (ultimo) {
      hecho_.notify_all();
    }
  }

  void Bucle(uint32_t indice) {
    char nombre[32];
    std::snprintf(nombre, sizeof(nombre), "copias D3D12 %u", indice);
    nfsmw::carga::NombrarHiloActual(nombre);
    for (;;) {
      std::vector<TrabajoCopiaD3D12> lote;
      {
        std::unique_lock<std::mutex> lk(m_);
        trabajo_.wait(lk, [&] { return salir_ || !cola_.empty(); });
        if (cola_.empty()) {
          return;  // salir_
        }
        lote = std::move(cola_.front());
        cola_.pop_front();
      }
      bytes_hilos_.fetch_add(Copiar(lote), std::memory_order_relaxed);
      Terminar(std::move(lote));
    }
  }

  void Parar() {
    if (hilos_.empty()) {
      return;
    }
    Esperar();
    {
      std::lock_guard<std::mutex> g(m_);
      salir_ = true;
    }
    trabajo_.notify_all();
    for (std::thread& h : hilos_) {
      h.join();
    }
    hilos_.clear();
  }

  std::vector<std::thread> hilos_;
  std::mutex m_;
  std::condition_variable trabajo_;  // a batch in the queue, or salir_
  std::condition_variable hecho_;    // pendientes_ reached 0
  std::deque<std::vector<TrabajoCopiaD3D12>> cola_;
  std::vector<std::vector<TrabajoCopiaD3D12>> libres_;  // emptied batches, to reuse their memory
  std::atomic<uint32_t> pendientes_{0};  // published batches not finished (changed under m_)
  bool salir_ = false;
  // Ring thread only.
  std::vector<TrabajoCopiaD3D12> lote_;
  uint32_t bytes_lote_ = 0;
  uint64_t encoladas_ = 0;
  uint64_t bytes_anillo_ = 0;
  uint64_t esperas_ = 0;
  uint64_t ns_esperando_ = 0;
  std::atomic<uint64_t> bytes_hilos_{0};
};

// State that is only set when it changes. Valid only while `valido` and in the submission `envio`.
struct EstadoAplicado {
  bool valido = false;
  uint64_t envio = 0;
  ID3D12PipelineState* pso = nullptr;
  std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 4> rtv{};
  uint32_t num_rtv = 0;
  D3D12_CPU_DESCRIPTOR_HANDLE dsv = {};
  D3D12_VIEWPORT viewport = {};
  D3D12_RECT tijera = {};
  uint32_t ref_estencil = UINT32_MAX;
  float factor[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
  D3D_PRIMITIVE_TOPOLOGY topologia = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
  std::array<D3D12_GPU_VIRTUAL_ADDRESS, 3> cbv{};
  D3D12_GPU_DESCRIPTOR_HANDLE tabla = {};
  bool vacia = false;  // the zero stream is bound
};

class DibujosD3D12Impl final : public DibujosD3D12 {
 public:
  DibujosD3D12Impl(d3d12::ContextoD3D12* contexto, rex::memory::Memory* memoria, ContextoDestinosD3D12* destinos)
      : contexto_(contexto), memoria_(memoria), destinos_(destinos) {}

  ~DibujosD3D12Impl() override {
    // The copies in flight write into upload memory of the context: finished before anything goes, and the context
    // (which outlives this object) stops calling back.
    contexto_->AntesDeEnviar(nullptr);
    copiadores_.Esperar();
    // Resources wait in the context until the GPU is done with them; pipelines and the root signature are not
    // resources, so the GPU must have finished everything submitted before they go.
    contexto_->EsperarTodo();
    for (auto& [clave, t] : texturas_) Soltar(t);
    for (TexturaD3D12& t : vacias_) Soltar(t);
    contexto_->Diferir(std::move(ceros_));
    if (rtv_nulo_.ptr) contexto_->Rtv().Liberar(rtv_nulo_);
  }

  bool Inicializar() {
    if (!(contexto_->dxbc() ? compilador_.IniciarFxc() : compilador_.Iniciar())) {
      REXLOG_ERROR("[nativo] C6 D3D12: {}", compilador_.error());
      return false;
    }
    ID3D12Device* dispositivo = contexto_->dispositivo();
    // The library's root signature (nfsmw_d3d12_shaders.h): three root CBVs, a table per texture heap and the
    // sampler table, every range unbounded (the shaders declare unbounded arrays).
    {
      D3D12_DESCRIPTOR_RANGE rangos[4] = {};
      for (uint32_t i = 0; i < 3; ++i) {
        rangos[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        rangos[i].NumDescriptors = UINT_MAX;
        rangos[i].BaseShaderRegister = 0;
        rangos[i].RegisterSpace = i;
      }
      rangos[3].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
      rangos[3].NumDescriptors = UINT_MAX;
      D3D12_ROOT_PARAMETER parametros[d3d12::kParametros] = {};
      for (uint32_t i = 0; i < 3; ++i) {
        parametros[d3d12::kParametroVertices + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        parametros[d3d12::kParametroVertices + i].Descriptor.ShaderRegister = i;
        parametros[d3d12::kParametroVertices + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      }
      for (uint32_t i = 0; i < 4; ++i) {
        D3D12_ROOT_PARAMETER& p = parametros[d3d12::kParametroTex2D + i];
        p.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p.DescriptorTable.NumDescriptorRanges = 1;
        p.DescriptorTable.pDescriptorRanges = &rangos[i];
        p.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
      }
      D3D12_ROOT_SIGNATURE_DESC desc = {};
      desc.NumParameters = d3d12::kParametros;
      desc.pParameters = parametros;
      desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
      firma_ = contexto_->CrearFirma(desc, "de los dibujos");
      if (!firma_) {
        return false;
      }
    }
    // A null render target view for the gaps between color targets.
    rtv_nulo_ = contexto_->Rtv().Reservar();
    if (!rtv_nulo_.ptr) {
      return false;
    }
    D3D12_RENDER_TARGET_VIEW_DESC nulo = {};
    nulo.Format = kFormatoColor;
    nulo.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    dispositivo->CreateRenderTargetView(nullptr, &nulo, rtv_nulo_);
    // The zero stream: 256 bytes of an upload buffer, read with stride 0.
    {
      D3D12_HEAP_PROPERTIES monton = {};
      monton.Type = D3D12_HEAP_TYPE_UPLOAD;
      D3D12_RESOURCE_DESC desc = {};
      desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      desc.Width = 256;
      desc.Height = 1;
      desc.DepthOrArraySize = 1;
      desc.MipLevels = 1;
      desc.SampleDesc.Count = 1;
      desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      void* mapa = nullptr;
      if (FAILED(dispositivo->CreateCommittedResource(&monton, D3D12_HEAP_FLAG_NONE, &desc,
                                                      D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                      IID_PPV_ARGS(&ceros_))) ||
          FAILED(ceros_->Map(0, nullptr, &mapa))) {
        REXLOG_ERROR("[nativo] C6 D3D12: no se pudo crear el stream de ceros");
        return false;
      }
      std::memset(mapa, 0, 256);
      ceros_->Unmap(0, nullptr);
    }
    // One empty texture per dimension, transparent black, for the registers without a texture.
    if (!contexto_->Abrir()) {
      return false;
    }
    for (uint32_t d = 0; d < 3; ++d) {
      TexturaD3D12& t = vacias_[d];
      if (!CrearRecurso(t, d, kFormatoColor, 1, 1, 1, 1)) {
        return false;
      }
      std::vector<uint8_t> ceros(4 * 6, 0);
      std::array<uint32_t, 16> desplazamientos{};
      SubirSubrecursos(t, ceros.data(), desplazamientos, 4, 1, d == 2 ? 6 : 1, 1, 1, 1);
      Transicion(t, kEstadoLectura);
      vistas_vacias_[d] = VistaTextura(t, kSwizzleTexRGBA);
    }
    // The first sampler (index 0): what a register without a texture samples with.
    D3D12_SAMPLER_DESC puntual = {};
    puntual.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    puntual.AddressU = puntual.AddressV = puntual.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    puntual.MaxLOD = D3D12_FLOAT32_MAX;
    contexto_->Muestreador(puntual);
    LeerAjustes();
    if (const int32_t hilos = REXCVAR_GET(nfsmw_nativo_d3d12_copias_hilos); hilos > 0) {
      copiadores_.Arrancar(uint32_t(hilos));
      if (copiadores_.Activos()) {
        contexto_->AntesDeEnviar([this] { copiadores_.Esperar(); });
      }
      minimo_bytes_hilo_ = uint32_t(REXCVAR_GET(nfsmw_nativo_d3d12_copias_minimo));
      REXLOG_INFO("[nativo] C6 D3D12: copias de vertices en {} hilos (desde {} bytes; nfsmw_nativo_d3d12_copias_hilos)",
                  hilos, minimo_bytes_hilo_);
    }
    REXLOG_INFO("[nativo] C6 D3D12: dibujos sobre DXIL (biblioteca de Vulkan convertida con SPIRV-Cross); mips {}, "
                "PCF barato {}, anisotropico {}; sin duplicar vertices {}, sombras sin vegetacion {}, saltar "
                "invisibles {}, Z temprana {}",
                mipmaps_ ? "SI" : "no", pcf_barato_ ? "SI" : "no", anisotropico_, dedupe_ ? "SI" : "no",
                sin_vegetacion_ ? "SI" : "no", saltar_invisibles_ ? "SI" : "no", z_temprana_ ? "SI" : "no");
    return true;
  }

  void EstadoPerdido() override { estado_.valido = false; }

  void EsperarCopias() override { copiadores_.Esperar(); }

  void FinDeFotograma() override {
    ++fotograma_;
    InformeCopias();
    copias_.Vaciar();
    LeerAjustes();
    ExpulsarTexturasSiHaceFalta();
    if (fotograma_ % 1800 == 0) {
      REXLOG_INFO("[nativo] C6 D3D12: {} dibujos, {} rechazados; saltados {} de vegetacion en sombras y {} invisibles; "
                  "{} con Z temprana; vertices reutilizados {} veces ({} MB); programas {} ({} compilados en {:.0f} "
                  "ms, {} shaders con DXC y {} de la cache); pipelines {} ({} creados y {} de la cache); texturas {} ({} MB)",
                  dibujados_, rechazados_, saltados_vegetacion_, saltados_invisibles_, dibujos_z_temprana_,
                  aciertos_dedupe_, bytes_dedupe_ >> 20, programas_.size(), programas_compilados_, ms_programas_,
                  shaders_compilados_, contexto_->Dxil().aciertos(), psos_.size(), contexto_->Pipelines().creados(),
                  contexto_->Pipelines().cargados(), texturas_.size(), bytes_texturas_ >> 20);
    }
  }

  EstadisticasDibujos Estadisticas() const override {
    EstadisticasDibujos e;
    e.dibujados = dibujados_;
    e.rechazados = rechazados_;
    e.pipelines = psos_.size();
    e.texturas = texturas_.size();
    e.megas_texturas = bytes_texturas_ >> 20;
    e.subidas_textura = subidas_textura_;
    e.megas_subidos = bytes_subidos_ >> 20;
    e.bytes_vertices = bytes_vertices_;
    e.bytes_indices = bytes_indices_;
    e.dedupe_aciertos = aciertos_dedupe_;
    e.dedupe_bytes = bytes_dedupe_;
    for (uint32_t i = 0; i < kEtapasD3D12; ++i) {
      e.etapas_ns[i] = etapas_ns_[i];
    }
    e.nombres_etapas = kNombresEtapasD3D12;
    e.etapas_con_nombre = kEtapasD3D12;
    e.dibujados_cronometrados = dibujados_cronometrados_;
    for (const auto& [causa, n] : causas_) {
      e.causas.emplace_back(causa, n);
    }
    std::sort(e.causas.begin(), e.causas.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    return e;
  }

  bool Dibujar(const PeticionDibujo& p) override {
    cronometrar_ = (++cronometro_contador_ & (kCronometroCada - 1)) == 0;
    if (cronometrar_) {
      marca_ = std::chrono::steady_clock::now();
      etapas_dibujo_ = {};
    }
    const uint32_t* r = p.registros;
    if (!r || !p.vs || !p.vs->shader) {
      return false;
    }
    ID3D12GraphicsCommandList* lista = contexto_->Abrir();
    if (!lista) {
      return Rechazar(15, "no se pudo abrir la command list");
    }
    // --- Primitive type ------------------------------------------------------------------------------------
    const uint32_t modo_edram = r[gr::XE_GPU_REG_RB_MODECONTROL] & 0x7;
    if (modo_edram != uint32_t(xenos::EdramMode::kColorDepth) && modo_edram != 5) {
      return Rechazar(1, "modo EDRAM sin color ni profundidad");
    }
    // Mode 5 (depth only): no pixel shader (IsPixelShaderNeededWithRasterization).
    const EntradaShader* ps = modo_edram == uint32_t(xenos::EdramMode::kColorDepth) ? p.ps : nullptr;
    if (!ps && modo_edram == uint32_t(xenos::EdramMode::kColorDepth)) {
      return false;
    }
    if (ps && !ps->shader) {
      return false;
    }
    const uint32_t iniciador = r[gr::XE_GPU_REG_VGT_DRAW_INITIATOR];
    const uint32_t tipo = iniciador & 0x3F;
    const uint32_t fuente = (iniciador >> 6) & 0x3;
    const bool indices32 = (iniciador >> 11) & 0x1;
    const uint32_t cuenta = iniciador >> 16;
    if (!cuenta) {
      return true;
    }
    D3D_PRIMITIVE_TOPOLOGY topologia;
    bool cuadrilateros = false;
    bool abanico = false;
    bool admite_reinicio = false;
    switch (tipo) {
      case 2: topologia = D3D_PRIMITIVE_TOPOLOGY_LINELIST; break;
      case 3: topologia = D3D_PRIMITIVE_TOPOLOGY_LINESTRIP; admite_reinicio = true; break;
      case 4: topologia = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; break;
      case 5: topologia = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; abanico = true; admite_reinicio = true; break;
      case 6: topologia = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP; admite_reinicio = true; break;
      case 13: topologia = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; cuadrilateros = true; break;
      default: return Rechazar(100 + tipo, "tipo de primitiva todavia no soportado");
    }
    if (fuente == uint32_t(xenos::SourceSelect::kImmediate)) {
      return Rechazar(2, "indices inmediatos");
    }
    const bool sin_recorte = (r[gr::XE_GPU_REG_PA_CL_CLIP_CNTL] >> 16) & 0x1;
    const uint32_t modo_sc = r[gr::XE_GPU_REG_PA_SU_SC_MODE_CNTL];
    if (((modo_sc >> 3) & 0x3) == 2 && ((modo_sc >> 5) & 0x7) != 2) {
      return Rechazar(4, "poligonos dibujados como puntos o lineas");
    }
    // Both faces culled: nothing of a triangle is drawn (D3D12 cannot cull both).
    if (tipo >= 4 && (modo_sc & 0x3) == 0x3) {
      return true;
    }
    const EntradaD3D12* entrada = EntradaDe(p);
    if (!entrada) {
      return false;
    }
    Etapa(0);

    // --- Render targets ------------------------------------------------------------------------------------
    const uint32_t pitch = r[gr::XE_GPU_REG_RB_SURFACE_INFO] & 0x3FFF;
    const uint32_t mascara_registro =
        modo_edram == uint32_t(xenos::EdramMode::kColorDepth) ? r[gr::XE_GPU_REG_RB_COLOR_MASK] : 0;
    static constexpr uint32_t kInfoColor[4] = {gr::XE_GPU_REG_RB_COLOR_INFO, gr::XE_GPU_REG_RB_COLOR1_INFO,
                                               gr::XE_GPU_REG_RB_COLOR2_INFO, gr::XE_GPU_REG_RB_COLOR3_INFO};
    uint64_t claves[5] = {};
    uint32_t mascaras = 0;
    bool hay_destino = false;
    for (uint32_t i = 0; i < 4; ++i) {
      const uint32_t mascara = (mascara_registro >> (i * 4)) & 0xF;
      if (!mascara || !ps || !((ps->salidas >> i) & 0x1)) {
        continue;
      }
      const uint32_t info = r[kInfoColor[i]];
      const uint32_t formato = (info >> 16) & 0xF;
      if (formato != uint32_t(xenos::ColorRenderTargetFormat::k_8_8_8_8) &&
          formato != uint32_t(xenos::ColorRenderTargetFormat::k_8_8_8_8_GAMMA)) {
        return Rechazar(200 + formato, "formato de destino de color todavia no soportado");
      }
      claves[i] = (uint64_t(1) << 63) | (uint64_t(info & 0xFFF) << 24) | (uint64_t(formato) << 16) | pitch;
      mascaras |= mascara << (i * 4);
      hay_destino = true;
    }
    const uint32_t control_profundidad = r[gr::XE_GPU_REG_RB_DEPTHCONTROL];
    if (control_profundidad & 0x3) {  // stencil o z
      const uint32_t info = r[gr::XE_GPU_REG_RB_DEPTH_INFO];
      claves[4] = (uint64_t(1) << 62) | (uint64_t(info & 0xFFF) << 24) | (uint64_t((info >> 16) & 0x1) << 16) | pitch;
      hay_destino = true;
    }
    if (!hay_destino || !pitch) {
      return true;  // writes nothing visible
    }
    // No game occlusion query is ever open here: OclusionGpuPermitida is false and the system uses its safe mode.
    // Draws that cannot change a single pixel (nfsmw_nativo_saltar_invisibles, as in Vulkan and GLES).
    if (saltar_invisibles_ && mascaras) {
      static constexpr uint32_t kMezclaDe[4] = {gr::XE_GPU_REG_RB_BLENDCONTROL0, gr::XE_GPU_REG_RB_BLENDCONTROL1,
                                                gr::XE_GPU_REG_RB_BLENDCONTROL2, gr::XE_GPU_REG_RB_BLENDCONTROL3};
      const uint32_t cc = r[gr::XE_GPU_REG_RB_COLORCONTROL];
      const bool alfa_nunca = ((cc >> 3) & 0x1) && (cc & 0x7) == 0;
      uint32_t utiles = 0;
      for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t mascara = (mascaras >> (i * 4)) & 0xF;
        if (!mascara) {
          continue;
        }
        const uint32_t m = r[kMezclaDe[i]] & 0x1FFF1FFF;
        const bool copia_color = (m & 0x1F) == 0 && ((m >> 8) & 0x1F) == 1 && ((m >> 5) & 0x7) == 0;
        const bool copia_alfa = ((m >> 16) & 0x1F) == 0 && ((m >> 24) & 0x1F) == 1 && ((m >> 21) & 0x7) == 0;
        if (((mascara & 0x7) && !copia_color) || ((mascara & 0x8) && !copia_alfa)) {
          utiles |= mascara << (i * 4);
        }
      }
      if (!utiles || alfa_nunca) {
        const uint32_t dc = r[gr::XE_GPU_REG_RB_DEPTHCONTROL];
        const bool deja_rastro = !alfa_nunca && ((((dc >> 1) & 0x1) && ((dc >> 2) & 0x1)) || (dc & 0x1));
        if (!deja_rastro) {
          ++saltados_invisibles_;
          return true;
        }
      }
    }
    // A pixel shader with no color to write that neither discards nor writes depth does nothing.
    if (!mascaras && ps) {
      const uint32_t cc = r[gr::XE_GPU_REG_RB_COLORCONTROL];
      const bool prueba_alfa = ((cc >> 3) & 0x1) && (cc & 0x7) != 7;
      if (!prueba_alfa && !ps->descarta && !(ps->salidas & 0x10)) {
        ps = nullptr;
      } else if (sin_vegetacion_) {
        // nfsmw_sombras_sin_vegetacion, as in Vulkan and GLES: the alpha-tested draws of the shadow map.
        ++saltados_vegetacion_;
        return true;
      }
    }

    // --- Depth bias (GetPreferredFacePolygonOffset) ------------------------------------------------------------
    float escala_sesgo = 0.0f, desplazamiento_sesgo = 0.0f;
    if (tipo >= 4) {
      if (((modo_sc >> 11) & 0x1) && !(modo_sc & 0x1)) {
        escala_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_FRONT_SCALE]);
        desplazamiento_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_FRONT_OFFSET]);
      }
      if (((modo_sc >> 12) & 0x1) && !((modo_sc >> 1) & 0x1) && escala_sesgo == 0.0f && desplazamiento_sesgo == 0.0f) {
        escala_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_BACK_SCALE]);
        desplazamiento_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_BACK_OFFSET]);
      }
    } else if ((modo_sc >> 13) & 0x1) {
      escala_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_FRONT_SCALE]);
      desplazamiento_sesgo = Flotante(r[gr::XE_GPU_REG_PA_SU_POLY_OFFSET_FRONT_OFFSET]);
    }
    float sesgo[2] = {
        desplazamiento_sesgo *
            (((r[gr::XE_GPU_REG_RB_DEPTH_INFO] >> 16) & 0x1) ? float(uint32_t(1) << 24) : float((uint32_t(1) << 24) - 1)),
        escala_sesgo * (1.0f / 16.0f)};
    // nfsmw_nativo_sombras_sesgo_*, as in Vulkan: only in the shadow map and only if the game does not set its own.
    const bool destino_sombras = pitch >= 1600 && claves[4] && !claves[0] && !claves[1] && !claves[2] && !claves[3];
    if (destino_sombras && tipo >= 4 && sesgo[0] == 0.0f && sesgo[1] == 0.0f &&
        (sombras_sesgo_constante_ != 0 || sombras_sesgo_pendiente_ != 0)) {
      sesgo[0] = float(sombras_sesgo_constante_) * 1000.0f;
      sesgo[1] = float(sombras_sesgo_pendiente_) * 0.1f;
    }

    // --- Indices ---------------------------------------------------------------------------------------------
    // 16 bits without restart go from the guest to the upload buffer as they are, the draw's base vertex taking
    // the minimum off; the rest is rebased to the first vertex on the CPU.
    const uint32_t desplazamiento = r[gr::XE_GPU_REG_VGT_INDX_OFFSET] & 0xFFFFFF;
    bool reinicio = admite_reinicio && ((modo_sc >> 21) & 0x1);
    uint32_t vmin = UINT32_MAX, vmax = 0;
    bool con_indices = false;
    bool indices_directos = false;
    D3D12_INDEX_BUFFER_VIEW vista_indices = {};
    uint32_t cuenta_indices = 0;
    int32_t ajuste_base = 0;  // the base vertex: minus the minimum of unrebased indices
    indices_.clear();
    if (fuente == uint32_t(xenos::SourceSelect::kDMA)) {
      const uint32_t tamano = r[gr::XE_GPU_REG_VGT_DMA_SIZE];
      const auto orden = static_cast<xenos::Endian>(tamano >> 30);
      const uint32_t bytes = indices32 ? 4 : 2;
      const uint32_t base = r[gr::XE_GPU_REG_VGT_DMA_BASE] & ~(bytes - 1);
      if (cuenta > (tamano & 0xFFFFFF) || uint64_t(base & 0x1FFFFFFF) + uint64_t(cuenta) * bytes > kMemoriaFisica) {
        return Rechazar(7, "indices fuera de su bufer");
      }
      const uint8_t* datos = memoria_->TranslatePhysical(base & 0x1FFFFFFF);
      const uint32_t indice_reinicio = r[gr::XE_GPU_REG_VGT_MULTI_PRIM_IB_RESET_INDX] & 0xFFFFFF;
      if (!indices32 && !reinicio && !cuadrilateros && !abanico && desplazamiento <= 0xFFFFFF - 0xFFFF &&
          (orden == xenos::Endian::k8in16 || orden == xenos::Endian::kNone)) {
        D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
        uint8_t* destino = contexto_->Subir(size_t(cuenta) * 2, 4, gpu);
        if (!destino) {
          return Rechazar(14, "no hay bufer de subida para los indices");
        }
        uint32_t minimo = 0, maximo = 0;
        IndicesDe16(datos, cuenta, reinterpret_cast<uint16_t*>(destino), orden == xenos::Endian::k8in16, minimo,
                    maximo);
        bytes_indices_ += size_t(cuenta) * 2;
        vmin = minimo + desplazamiento;
        vmax = maximo + desplazamiento;
        ajuste_base = -int32_t(minimo);
        cuenta_indices = cuenta;
        vista_indices = {gpu, UINT(cuenta * 2), DXGI_FORMAT_R16_UINT};
        indices_directos = true;
        con_indices = true;
      }
      if (!indices_directos) {
        indices_.resize(cuenta);
        for (uint32_t i = 0; i < cuenta; ++i) {
          uint32_t v;
          if (indices32) {
            uint32_t crudo;
            std::memcpy(&crudo, datos + size_t(i) * 4, 4);
            v = xenos::GpuSwap(crudo, orden) & 0xFFFFFF;
          } else {
            uint16_t crudo;
            std::memcpy(&crudo, datos + size_t(i) * 2, 2);
            v = xenos::GpuSwap(crudo, orden);
          }
          if (reinicio && v == indice_reinicio) {
            indices_[i] = UINT32_MAX;
            continue;
          }
          v = (v + desplazamiento) & 0xFFFFFF;
          vmin = std::min(vmin, v);
          vmax = std::max(vmax, v);
          indices_[i] = v;
        }
        if (vmin > vmax) {
          return true;  // resets only
        }
        con_indices = true;
      }
    } else {
      vmin = desplazamiento;
      vmax = desplazamiento + cuenta - 1;
      if (cuadrilateros || abanico) {
        indices_.resize(cuenta);
        for (uint32_t i = 0; i < cuenta; ++i) {
          indices_[i] = desplazamiento + i;
        }
        con_indices = true;
      }
    }
    if (vmax - vmin >= kMaxVerticesPorDibujo) {
      return Rechazar(8, "rango de vertices demasiado grande");
    }
    if (cuadrilateros) {
      const size_t n = indices_.size() / 4;
      convertidos_.resize(n * 6);
      for (size_t q = 0; q < n; ++q) {
        const uint32_t* i = &indices_[q * 4];
        uint32_t* o = &convertidos_[q * 6];
        o[0] = i[0]; o[1] = i[1]; o[2] = i[2];
        o[3] = i[0]; o[4] = i[2]; o[5] = i[3];
      }
      indices_.swap(convertidos_);
    }
    if (abanico) {
      // Each fan (between restarts) as a list: (first, k - 1, k), the same winding.
      convertidos_.clear();
      size_t inicio = 0;
      for (size_t i = 0; i <= indices_.size(); ++i) {
        if (i == indices_.size() || indices_[i] == UINT32_MAX) {
          for (size_t k = inicio + 2; k < i; ++k) {
            convertidos_.push_back(indices_[inicio]);
            convertidos_.push_back(indices_[k - 1]);
            convertidos_.push_back(indices_[k]);
          }
          inicio = i + 1;
        }
      }
      indices_.swap(convertidos_);
      reinicio = false;
      if (indices_.empty()) {
        return true;
      }
    }
    const uint32_t vertices = vmax - vmin + 1;

    // --- Vertex sources ----------------------------------------------------------------------------------------
    struct Origen {
      const uint8_t* datos;
      xenos::Endian orden;
      uint32_t bytes;
      uint32_t fisica;  // guest physical address of the first byte (vertex deduplication)
    };
    std::array<Origen, 16> origenes{};
    if (entrada->enlaces.size() > origenes.size()) {
      return Rechazar(9, "demasiados streams de vertices");
    }
    for (size_t b = 0; b < entrada->enlaces.size(); ++b) {
      const EnlaceD3D12& enlace = entrada->enlaces[b];
      const uint32_t d0 = r[kRegFetch + enlace.ranura * 2];
      const uint32_t d1 = r[kRegFetch + enlace.ranura * 2 + 1];
      if ((d0 & 0x3) != uint32_t(xenos::FetchConstantType::kVertex)) {
        return Rechazar(10, "fetch constant de vertices invalida");
      }
      const uint64_t direccion = uint64_t(d0 & 0x1FFFFFFC);
      const uint64_t disponibles = uint64_t((d1 >> 2) & 0xFFFFFF) * 4;
      const uint64_t inicio = uint64_t(vmin) * enlace.zancada;
      uint64_t necesarios = uint64_t(vertices) * enlace.zancada;
      if (inicio + necesarios > disponibles) {
        necesarios = disponibles > inicio ? (disponibles - inicio) / enlace.zancada * enlace.zancada : 0;
      }
      if (!necesarios || direccion + inicio + necesarios > kMemoriaFisica) {
        return Rechazar(12, "vertices fuera de la memoria");
      }
      origenes[b] = {memoria_->TranslatePhysical(uint32_t(direccion + inicio)), static_cast<xenos::Endian>(d1 & 0x3),
                     uint32_t(necesarios), uint32_t(direccion + inicio)};
    }

    Etapa(1);
    // --- Textures, samplers and shared constants -------------------------------------------------------------
    uint32_t compartidas[kPalabrasCompartidas] = {};
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kVaciasEnTabla + 16> fuentes{};
    uint32_t en_tabla = kVaciasEnTabla;
    for (uint32_t d = 0; d < kVaciasEnTabla; ++d) {
      fuentes[d] = vistas_vacias_[d];
    }
    if (ps) {
      uint32_t vistos = 0;  // registers already in the table
      for (const SamplerShader& sampler : ps->samplers) {
        if (sampler.registro >= 16 || ((vistos >> sampler.registro) & 1)) {
          continue;
        }
        vistos |= 1u << sampler.registro;
        const uint32_t* fetch = r + kRegFetch + uint32_t(sampler.registro) * 6;
        // nfsmw_reflejo_visibilidad: not measured here (no queries yet), so it counts as visible.
        if (medir_visibilidad_ && (fetch[0] & 0x3) == uint32_t(xenos::FetchConstantType::kTexture) &&
            ((fetch[1] & 0xFFFFF000u) & 0x1FFFFFFFu) == nfsmw::reflejo_demanda::kDireccion) {
          nfsmw::reflejo_demanda::AnotarVisible(false);
        }
        TexturaDeRegistro t;
        PrepararTextura(fetch, t);
        if (t.vista.ptr) {
          fuentes[en_tabla] = t.vista;
          compartidas[t.dimension * 16 + sampler.registro] = en_tabla - t.dimension;
          ++en_tabla;
        }
        compartidas[48 + sampler.registro] = t.muestreador;
        const float inv[2] = {t.ancho ? 1.0f / float(t.ancho) : 0.0f, t.alto ? 1.0f / float(t.alto) : 0.0f};
        std::memcpy(compartidas + kPalabraInvTamano + sampler.registro * 2, inv, sizeof(inv));
      }
    }
    Etapa(2);
    // The draw's descriptor table, or the previous draw's if it holds the same views in this submission.
    D3D12_GPU_DESCRIPTOR_HANDLE tabla = {};
    if (tabla_envio_ == contexto_->EnvioActual() && tabla_cuenta_ == en_tabla &&
        std::memcmp(tabla_fuentes_.data(), fuentes.data(), sizeof(fuentes[0]) * en_tabla) == 0) {
      tabla = tabla_gpu_;
    } else {
      D3D12_CPU_DESCRIPTOR_HANDLE cpu;
      if (!contexto_->Descriptores(en_tabla, cpu, tabla)) {
        // The submission's segment is full: what is recorded goes out and the draw continues in a new one.
        lista = contexto_->Renovar();
        estado_.valido = false;
        if (!lista || !contexto_->Descriptores(en_tabla, cpu, tabla)) {
          return Rechazar(16, "sin descriptores para las texturas");
        }
        ++envios_llenos_;
      }
      const UINT tamanos[kVaciasEnTabla + 16] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
      const UINT n = en_tabla;
      contexto_->dispositivo()->CopyDescriptors(1, &cpu, &n, n, fuentes.data(), tamanos,
                                                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      tabla_envio_ = contexto_->EnvioActual();
      tabla_cuenta_ = en_tabla;
      tabla_fuentes_ = fuentes;
      tabla_gpu_ = tabla;
    }

    Etapa(3);
    // --- Framebuffer -------------------------------------------------------------------------------------------
    std::array<ImagenD3D12*, 5> imagenes{};
    uint32_t fb_ancho = UINT32_MAX, fb_alto = UINT32_MAX;
    for (uint32_t i = 0; i < 5; ++i) {
      if (!claves[i]) continue;
      imagenes[i] = i < 4 ? destinos_->DestinoColor(uint32_t(claves[i] >> 24) & 0xFFF, uint32_t(claves[i] >> 16) & 0xF,
                                                    pitch)
                          : destinos_->DestinoProfundidad(uint32_t(claves[4] >> 24) & 0xFFF,
                                                          uint32_t(claves[4] >> 16) & 0x1, pitch);
      if (!imagenes[i]) {
        return Rechazar(i < 4 ? 40 : 41, i < 4 ? "no hay destino de color" : "no hay destino de profundidad");
      }
      fb_ancho = std::min(fb_ancho, imagenes[i]->ancho);
      fb_alto = std::min(fb_alto, imagenes[i]->alto);
    }
    // --- Framing (CalcularEncuadre) -----------------------------------------------------------------------------
    const uint32_t vte = r[gr::XE_GPU_REG_PA_CL_VTE_CNTL];
    float viewport[6];  // x, y, ancho, alto, z minima, z maxima
    float ndc[4];
    int32_t tijera[4];
    if (!CalcularEncuadre(r, vte, sin_recorte, modo_sc, fb_ancho, fb_alto, viewport, ndc, tijera)) {
      return true;  // empty viewport or scissor
    }
    // D3D12 has no negative viewport height: the flip goes into the NDC, as in GLES.
    bool volteado = false;
    if (viewport[3] < 0.0f) {
      viewport[1] += viewport[3];
      viewport[3] = -viewport[3];
      ndc[1] = -ndc[1];
      ndc[3] = -ndc[3];
      volteado = true;
    }
    uint32_t especializacion = entrada->especializacion;
    if (ps && ps->shader->huella == kHuellaComposicion && sin_desenfoque_) {
      especializacion |= kSpecSinDesenfoque;
    }
    const uint32_t control_color = r[gr::XE_GPU_REG_RB_COLORCONTROL];
    float umbral_alfa = 0.0f;
    uint32_t funcion_alfa = 7;  // always
    if (ps && ((control_color >> 3) & 0x1) && (control_color & 0x7) != 7) {
      umbral_alfa = Flotante(r[gr::XE_GPU_REG_RB_ALPHA_REF]);
      funcion_alfa = control_color & 0x7;
      especializacion |= 0x2;
      especializacion |= (funcion_alfa & 0x7u) << kSpecFuncionAlfaDesplazamiento;
    }
    especializacion |= kSpecInvTamanoTex;  // 1/size always goes in the shared constants
    if (pcf_barato_) {
      especializacion |= kSpecPcfBarato;
    }
    compartidas[64] = (r[kRegBooleanos] & 0xFFFF) | ((r[kRegBooleanos + 4] & 0xFFFF) << 16);
    compartidas[65] = 0;  // g_SwappedTexcoords
    if (!(r[gr::XE_GPU_REG_PA_SU_VTX_CNTL] & 0x1)) {  // PixelCenter::kD3DZero
      const float medio[2] = {1.0f / viewport[2], (volteado ? 1.0f : -1.0f) / viewport[3]};
      std::memcpy(&compartidas[66], medio, sizeof(medio));
    }
    std::memcpy(&compartidas[68], &umbral_alfa, sizeof(umbral_alfa));
    compartidas[69] = funcion_alfa;
    std::memcpy(&compartidas[70], ndc, sizeof(ndc));
    std::copy(entrada->remapeos.begin(), entrada->remapeos.end(), compartidas + 74);

    Etapa(4);
    // --- Program variants ------------------------------------------------------------------------------------
    // nfsmw_nativo_z_temprana, with Vulkan's conditions (see nfsmw_nativo_dibujos_gles.cpp).
    uint32_t variantes = 0;
    if (z_temprana_ && ps && claves[4] && mascaras) {
      const bool prueba_z = (control_profundidad >> 1) & 0x1;
      const bool escribe_z = prueba_z && ((control_profundidad >> 2) & 0x1);
      const bool estencil = control_profundidad & 0x1;
      const bool ps_escribe_z = ps->salidas & 0x10;
      const bool tardio = (especializacion & 0x2) || ps->descarta || ps_escribe_z;
      if (prueba_z && tardio && !escribe_z && !ps_escribe_z && !estencil && ps->shader->huella != kHuellaBrightPass &&
          ps->shader->huella != kHuellaComposicion) {
        variantes |= kVarianteZTemprana;
        ++dibujos_z_temprana_;
      }
    }
    const ProgramaD3D12* programa = ProgramaDe(*p.vs, *entrada, ps, especializacion, variantes);
    if (!programa) {
      return false;
    }

    // --- Pipeline ----------------------------------------------------------------------------------------------
    static constexpr uint32_t kMezcla[4] = {gr::XE_GPU_REG_RB_BLENDCONTROL0, gr::XE_GPU_REG_RB_BLENDCONTROL1,
                                            gr::XE_GPU_REG_RB_BLENDCONTROL2, gr::XE_GPU_REG_RB_BLENDCONTROL3};
    ClavePso clave;
    std::memset(&clave, 0, sizeof(clave));
    clave.programa = programa->id;
    for (uint32_t i = 0; i < 4; ++i) {
      if (claves[i]) {
        clave.mezcla[i] = r[kMezcla[i]] & 0x1FFF1FFF;
        clave.presentes |= 1u << i;
      }
    }
    clave.mascaras = mascaras;
    if (claves[4]) {
      clave.presentes |= 0x10;
      clave.profundidad = control_profundidad;
      if (control_profundidad & 0x1) {
        const uint32_t frente = r[gr::XE_GPU_REG_RB_STENCILREFMASK];
        clave.estencil = ((frente >> 8) & 0xFF) | (((frente >> 16) & 0xFF) << 8);
      }
    }
    clave.rasterizado = tipo >= 4 ? (modo_sc & 0x7) : 0;
    clave.sesgo_constante = int32_t(std::lround(sesgo[0]));
    clave.sesgo_pendiente = sesgo[1];
    const bool tira = topologia == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP || topologia == D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    // Rebased indices: 16 bits if the range fits below the reset value.
    const bool de_16 = indices_directos || (vmax - vmin < 0xFFFF && !(reinicio && indices32));
    const uint32_t corte = reinicio && tira && con_indices
                               ? (de_16 ? D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF
                                        : D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF)
                               : D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    clave.topologia = uint32_t(tipo == 2 || tipo == 3 ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
                                                      : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE) |
                      (corte << 8);
    ID3D12PipelineState* pso = PsoDe(clave, *programa);
    if (!pso) {
      return false;
    }

    Etapa(5);
    // --- Uploads: vertices, indices and constants ----------------------------------------------------------------
    const uint64_t envio = contexto_->EnvioActual();
    if (const uint32_t sincronizacion = g_sincronizaciones_anillo.load(std::memory_order_relaxed);
        sincronizacion != sincronizacion_copias_ || envio != envio_copias_) {
      copias_.Vaciar();
      sincronizacion_copias_ = sincronizacion;
      envio_copias_ = envio;
    }
    std::array<D3D12_VERTEX_BUFFER_VIEW, 16> vistas_vertices{};
    for (size_t b = 0; b < entrada->enlaces.size(); ++b) {
      const Origen& origen = origenes[b];
      const uint64_t clave_copia =
          uint64_t(origen.fisica) | (uint64_t(origen.bytes) << 32) | (uint64_t(origen.orden) << 62);
      D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
      if (dedupe_) {
        if (const D3D12_GPU_VIRTUAL_ADDRESS copia = copias_.Buscar(clave_copia); copia != 0) {
          gpu = copia;
          ++aciertos_dedupe_;
          bytes_dedupe_ += origen.bytes;
        }
      }
      if (!gpu) {
        uint8_t* destino = contexto_->Subir(origen.bytes, 16, gpu);
        if (!destino) {
          return Rechazar(13, "no hay bufer de subida para los vertices");
        }
        if (origen.bytes >= minimo_bytes_hilo_ && copiadores_.Activos()) {
          copiadores_.Encolar({origen.datos, destino, origen.bytes / 4, origen.orden});
        } else {
          CopiarPalabras(origen.datos, destino, origen.bytes / 4, origen.orden);
        }
        bytes_vertices_ += origen.bytes;
        if (dedupe_) {
          copias_.Poner(clave_copia, gpu);
        }
      }
      vistas_vertices[b] = {gpu, origen.bytes, entrada->enlaces[b].zancada};
    }
    if (con_indices && !indices_directos) {
      // Rebased to vmin (the copy of the vertices starts there); the reset index stays as it is.
      const size_t n = indices_.size();
      D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
      uint8_t* destino = contexto_->Subir(n * (de_16 ? 2 : 4), 4, gpu);
      if (!destino) {
        return Rechazar(14, "no hay bufer de subida para los indices");
      }
      if (de_16) {
        uint16_t* salida = reinterpret_cast<uint16_t*>(destino);
        for (size_t i = 0; i < n; ++i) {
          salida[i] = indices_[i] == UINT32_MAX ? uint16_t(0xFFFF) : uint16_t(indices_[i] - vmin);
        }
      } else {
        uint32_t* salida = reinterpret_cast<uint32_t*>(destino);
        for (size_t i = 0; i < n; ++i) {
          salida[i] = indices_[i] == UINT32_MAX ? UINT32_MAX : indices_[i] - vmin;
        }
      }
      bytes_indices_ += n * (de_16 ? 2 : 4);
      cuenta_indices = uint32_t(n);
      vista_indices = {gpu, UINT(n * (de_16 ? 2 : 4)), de_16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT};
    }
    // The float constants, reused while their generation and their submission last. The whole block is reserved
    // (the cbuffer is declared whole), but only the registers the shader reads are copied
    // (EntradaShader::constantes_bytes; the whole block if it indexes an array), as in Vulkan. The copy of the
    // whole 4 KB + 3.5 KB per draw was ~7 % of the ring thread on the Xbox One (memcpy to the upload heap).
    // A later shader of the same generation that reads more registers copies again.
    const uint32_t bytes_vs = std::min<uint32_t>(p.vs->constantes_bytes, kBytesVs);
    if (constantes_vs_generacion_ != p.generacion_constantes_vs || constantes_vs_envio_ != envio ||
        bytes_vs > constantes_vs_bytes_) {
      uint8_t* destino = contexto_->Subir(kBytesVs, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, constantes_vs_);
      if (!destino) return Rechazar(17, "no hay bufer de subida para las constantes");
      std::memcpy(destino, r + kRegConstantesVs, bytes_vs);
      constantes_vs_generacion_ = p.generacion_constantes_vs;
      constantes_vs_envio_ = envio;
      constantes_vs_bytes_ = bytes_vs;
    }
    const uint32_t bytes_ps = ps ? std::min<uint32_t>(ps->constantes_bytes, kBytesPs) : 0;
    if (ps && (constantes_ps_generacion_ != p.generacion_constantes_ps || constantes_ps_envio_ != envio ||
               bytes_ps > constantes_ps_bytes_)) {
      uint8_t* destino = contexto_->Subir(kBytesPs, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, constantes_ps_);
      if (!destino) return Rechazar(17, "no hay bufer de subida para las constantes");
      std::memcpy(destino, r + kRegConstantesPs, bytes_ps);
      constantes_ps_generacion_ = p.generacion_constantes_ps;
      constantes_ps_envio_ = envio;
      constantes_ps_bytes_ = bytes_ps;
    }
    if (compartidas_envio_ != envio || std::memcmp(compartidas, compartidas_previas_, sizeof(compartidas)) != 0) {
      uint8_t* destino =
          contexto_->Subir(kBytesCompartidas, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT, compartidas_gpu_);
      if (!destino) return Rechazar(17, "no hay bufer de subida para las constantes");
      std::memset(destino, 0, kBytesCompartidas);
      std::memcpy(destino, compartidas, sizeof(compartidas));
      std::memcpy(compartidas_previas_, compartidas, sizeof(compartidas));
      compartidas_envio_ = envio;
    }

    Etapa(6);
    // --- State and draw ----------------------------------------------------------------------------------------
    if (!estado_.valido || estado_.envio != envio) {
      estado_ = EstadoAplicado{};
      estado_.valido = true;
      estado_.envio = envio;
      lista->SetGraphicsRootSignature(firma_.Get());
      lista->SetGraphicsRootDescriptorTable(d3d12::kParametroSamplers, contexto_->TablaMuestreadores());
    }
    // Render targets in their states (the textures were already put in theirs by PrepararTextura).
    std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 4> rtv{};
    uint32_t num_rtv = 0;
    for (uint32_t i = 0; i < 4; ++i) {
      if (imagenes[i]) {
        destinos_->Transicion(*imagenes[i], D3D12_RESOURCE_STATE_RENDER_TARGET);
        rtv[i] = imagenes[i]->vista;
        num_rtv = i + 1;
      } else {
        rtv[i] = rtv_nulo_;
      }
    }
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = {};
    if (imagenes[4]) {
      destinos_->Transicion(*imagenes[4], D3D12_RESOURCE_STATE_DEPTH_WRITE);
      dsv = imagenes[4]->vista;
    }
    if (num_rtv != estado_.num_rtv || dsv.ptr != estado_.dsv.ptr ||
        std::memcmp(rtv.data(), estado_.rtv.data(), sizeof(rtv[0]) * num_rtv) != 0) {
      lista->OMSetRenderTargets(num_rtv, num_rtv ? rtv.data() : nullptr, FALSE, dsv.ptr ? &dsv : nullptr);
      estado_.rtv = rtv;
      estado_.num_rtv = num_rtv;
      estado_.dsv = dsv;
    }
    if (estado_.pso != pso) {
      lista->SetPipelineState(pso);
      estado_.pso = pso;
    }
    const std::array<D3D12_GPU_VIRTUAL_ADDRESS, 3> cbv = {constantes_vs_, ps ? constantes_ps_ : constantes_vs_,
                                                          compartidas_gpu_};
    for (uint32_t i = 0; i < 3; ++i) {
      if (estado_.cbv[i] != cbv[i]) {
        lista->SetGraphicsRootConstantBufferView(d3d12::kParametroVertices + i, cbv[i]);
        estado_.cbv[i] = cbv[i];
      }
    }
    if (estado_.tabla.ptr != tabla.ptr) {
      const UINT64 paso = contexto_->provider().GetViewDescriptorSize();
      lista->SetGraphicsRootDescriptorTable(d3d12::kParametroTex2D, tabla);
      lista->SetGraphicsRootDescriptorTable(d3d12::kParametroTex3D, {tabla.ptr + paso});
      lista->SetGraphicsRootDescriptorTable(d3d12::kParametroTexCubo, {tabla.ptr + paso * 2});
      estado_.tabla = tabla;
    }
    if (estado_.topologia != topologia) {
      lista->IASetPrimitiveTopology(topologia);
      estado_.topologia = topologia;
    }
    const D3D12_VIEWPORT vp = {viewport[0], viewport[1], viewport[2], viewport[3], viewport[4], viewport[5]};
    if (std::memcmp(&vp, &estado_.viewport, sizeof(vp)) != 0) {
      lista->RSSetViewports(1, &vp);
      estado_.viewport = vp;
    }
    const D3D12_RECT tij = {tijera[0], tijera[1], tijera[0] + tijera[2], tijera[1] + tijera[3]};
    if (std::memcmp(&tij, &estado_.tijera, sizeof(tij)) != 0) {
      lista->RSSetScissorRects(1, &tij);
      estado_.tijera = tij;
    }
    if (claves[4] && (control_profundidad & 0x1)) {
      // D3D12 has one reference for both faces: the front one's.
      const uint32_t ref = r[gr::XE_GPU_REG_RB_STENCILREFMASK] & 0xFF;
      if (ref != estado_.ref_estencil) {
        lista->OMSetStencilRef(ref);
        estado_.ref_estencil = ref;
      }
    }
    if (mascaras) {
      float factor[4] = {Flotante(r[gr::XE_GPU_REG_RB_BLEND_RED]), Flotante(r[gr::XE_GPU_REG_RB_BLEND_GREEN]),
                         Flotante(r[gr::XE_GPU_REG_RB_BLEND_BLUE]), Flotante(r[gr::XE_GPU_REG_RB_BLEND_ALPHA])};
      if (SoloAlfaConstante(clave)) {
        factor[0] = factor[1] = factor[2] = factor[3];
      }
      if (std::memcmp(factor, estado_.factor, sizeof(factor)) != 0) {
        lista->OMSetBlendFactor(factor);
        std::memcpy(estado_.factor, factor, sizeof(factor));
      }
    }
    if (!entrada->enlaces.empty()) {
      lista->IASetVertexBuffers(0, UINT(entrada->enlaces.size()), vistas_vertices.data());
    }
    if (programa->usa_vacia && !estado_.vacia) {
      const D3D12_VERTEX_BUFFER_VIEW vacia = {ceros_->GetGPUVirtualAddress(), 256, 0};
      lista->IASetVertexBuffers(kRanuraVacia, 1, &vacia);
      estado_.vacia = true;
    }
    if (con_indices) {
      lista->IASetIndexBuffer(&vista_indices);
      lista->DrawIndexedInstanced(cuenta_indices, 1, 0, ajuste_base, 0);
    } else {
      lista->DrawInstanced(cuenta, 1, 0, 0);
    }
    ++dibujados_;
    if (cronometrar_) {
      Etapa(7);
      // Only recorded draws count: the divisor is the recorded ones, as in Vulkan.
      for (uint32_t i = 0; i < kEtapasD3D12; ++i) {
        etapas_ns_[i] += etapas_dibujo_[i];
      }
      ++dibujados_cronometrados_;
    }
    return true;
  }

 private:
  void InformeCopias() {
    if (!copiadores_.Activos()) {
      return;
    }
    const auto ahora = std::chrono::steady_clock::now();
    if (informe_copias_.time_since_epoch().count() == 0) {
      informe_copias_ = ahora;
      return;
    }
    const double s = std::chrono::duration<double>(ahora - informe_copias_).count();
    if (s < 10.0) {
      return;
    }
    informe_copias_ = ahora;
    const std::array<uint64_t, 5> c = {copiadores_.encoladas(), copiadores_.bytes_hilos(), copiadores_.bytes_anillo(),
                                       copiadores_.esperas(), copiadores_.ns_esperando()};
    std::array<double, 5> dif{};
    for (size_t i = 0; i < c.size(); ++i) {
      dif[i] = double(c[i] - copias_previas_[i]);
    }
    copias_previas_ = c;
    const auto d = [&](size_t i) { return dif[i]; };
    const double total = d(1) + d(2);
    REXLOG_INFO("[nativo] D3D12 copias en hilos, ultimos {:.1f} s: {:.0f} copias ({:.1f} MB/s); {:.0f} % por los hilos y "
                "{:.0f} % por el anillo mientras esperaba; {:.0f} esperas/s con trabajo pendiente, {:.1f} ms/s esperando "
                "({:.1f} us cada una)",
                s, d(0), total / 1048576.0 / s, total ? 100.0 * d(1) / total : 0.0, total ? 100.0 * d(2) / total : 0.0,
                d(3) / s, d(4) / 1e6 / s, d(3) ? d(4) / 1e3 / d(3) : 0.0);
  }

  // Closes stage `etapa` of the timed draw. It goes to etapas_dibujo_ and only reaches etapas_ns_ if the draw is
  // recorded, so the draws that are rejected or skipped halfway do not count.
  void Etapa(uint32_t etapa) {
    if (!cronometrar_) {
      return;
    }
    const auto ahora = std::chrono::steady_clock::now();
    etapas_dibujo_[etapa] += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(ahora - marca_).count());
    marca_ = ahora;
  }

  bool Rechazar(uint32_t causa, const char* texto) {
    ++rechazados_;
    ++causas_[causa];
    if (avisados_.insert(causa).second) {
      REXLOG_WARN("[nativo] C6 D3D12: {} (causa {})", texto, causa);
    }
    return false;
  }

  void Avisar(uint32_t causa, const char* texto) {
    if (avisados_.insert(causa).second) {
      REXLOG_WARN("[nativo] C6 D3D12: {} (causa {})", texto, causa);
    }
  }

  void LeerAjustes() {
    sin_desenfoque_ = REXCVAR_GET(nfsmw_nativo_sin_desenfoque);
    pcf_barato_ = REXCVAR_GET(nfsmw_nativo_pcf_barato);
    ++generacion_texturas_;  // PrepararTextura's cache depends on both
    mipmaps_ = REXCVAR_GET(nfsmw_nativo_mipmaps);
    anisotropico_ = std::clamp(REXCVAR_GET(nfsmw_nativo_anisotropico), 0, 16);
    sombras_sesgo_pendiente_ = REXCVAR_GET(nfsmw_nativo_sombras_sesgo_pendiente);
    sombras_sesgo_constante_ = REXCVAR_GET(nfsmw_nativo_sombras_sesgo_constante);
    dedupe_ = REXCVAR_GET(nfsmw_nativo_dedupe_vertices);
    sin_vegetacion_ = REXCVAR_GET(nfsmw_sombras_sin_vegetacion);
    saltar_invisibles_ = REXCVAR_GET(nfsmw_nativo_saltar_invisibles);
    z_temprana_ = REXCVAR_GET(nfsmw_nativo_z_temprana);
    medir_visibilidad_ = nfsmw::reflejo_demanda::MedirVisibilidad();
  }

  // The blend factor is (a, a, a, a) when the draw uses the constant alpha in a color factor and never the constant
  // color (D3D12's blend factor is one RGBA for both).
  static bool SoloAlfaConstante(const ClavePso& clave) {
    bool alfa = false, color = false;
    for (uint32_t i = 0; i < 4; ++i) {
      const uint32_t m = clave.mezcla[i];
      for (const uint32_t f : {m & 0x1F, (m >> 8) & 0x1F}) {
        alfa |= f == 14 || f == 15;
        color |= f == 12 || f == 13;
      }
    }
    return alfa && !color;
  }

  // --- Vertex input (CalcularEntrada) --------------------------------------------------------------------------

  const EntradaD3D12* EntradaDe(const PeticionDibujo& p) {
    if (entrada_generacion_ == p.generacion_vs && entrada_vs_ == p.vs && entrada_actual_) {
      return entrada_actual_;
    }
    const EntradaShader& vs = *p.vs;
    const auto& parcheado = p.vs_microcodigo;
    if (parcheado.size() != vs.microcodigo.size() || vs.elementos.size() > 32) {
      Rechazar(20, "el VS del anillo no tiene la longitud del contenedor");
      return nullptr;
    }
    std::array<uint32_t, 32 * 6> palabras;
    size_t n = 0;
    for (const ElementoVertice& elemento : vs.elementos) {
      const size_t i = size_t(elemento.instruccion) * 3;
      if (i + 2 >= parcheado.size()) {
        Rechazar(20, "el VS del anillo no tiene la longitud del contenedor");
        return nullptr;
      }
      palabras[n++] = (uint32_t(elemento.instruccion) << 16) | (uint32_t(elemento.uso) << 8) | elemento.indice_uso;
      palabras[n++] = vs.microcodigo[i];
      palabras[n++] = vs.microcodigo[i + 1];
      palabras[n++] = parcheado[i];
      palabras[n++] = parcheado[i + 1];
      palabras[n++] = parcheado[i + 2];
    }
    const uint64_t clave = XXH3_64bits_withSeed(palabras.data(), n * sizeof(uint32_t), uint64_t(uintptr_t(p.vs)));
    auto it = entradas_.find(clave);
    if (it == entradas_.end()) {
      EntradaD3D12 entrada;
      if (!CalcularEntrada(p, entrada)) {
        return nullptr;
      }
      it = entradas_.emplace(clave, std::move(entrada)).first;
    }
    entrada_generacion_ = p.generacion_vs;
    entrada_vs_ = p.vs;
    entrada_actual_ = &it->second;
    return entrada_actual_;
  }

  bool CalcularEntrada(const PeticionDibujo& p, EntradaD3D12& entrada) {
    const EntradaShader& vs = *p.vs;
    const auto& parcheado = p.vs_microcodigo;
    entrada.remapeos.fill(kRemapeoIdentidad);
    uint32_t ubicaciones_usadas = 0;
    for (const ElementoVertice& elemento : vs.elementos) {
      const uint32_t registro = (vs.microcodigo[size_t(elemento.instruccion) * 3] >> 12) & 0x3F;
      const uint32_t original = vs.microcodigo[size_t(elemento.instruccion) * 3 + 1] & 0xFFF;
      size_t q = SIZE_MAX;
      for (const ElementoVertice& otro : vs.elementos) {
        const size_t i = size_t(otro.instruccion) * 3;
        if (((parcheado[i] >> 12) & 0x3F) != registro || (parcheado[i] & 0x1F) != 0) {
          continue;
        }
        if (q == SIZE_MAX) {
          q = i;
        }
        if (MascaraEscrita(parcheado[i + 1] & 0xFFF) == MascaraEscrita(original)) {
          q = i;  // the one that writes the same components
          break;
        }
      }
      if (q == SIZE_MAX) {
        return Rechazar(21, "fetch de vertices no encontrado en el VS parcheado");
      }
      const uint32_t d0 = parcheado[q], d1 = parcheado[q + 1], d2 = parcheado[q + 2];
      const uint32_t ranura = ((d0 >> 20) & 0x1F) * 3 + ((d0 >> 25) & 0x3);
      const uint32_t formato = (d1 >> 16) & 0x3F;
      const uint32_t zancada = (d2 & 0xFF) * 4;
      const int32_t offset = (int32_t(d2 << 1) >> 9) * 4;
      const int32_t ubicacion = UbicacionDeUso(elemento.uso, elemento.indice_uso);
      if (ubicacion < 0 || ubicacion >= 16 || ((ubicaciones_usadas >> ubicacion) & 0x1)) {
        Avisar(22, "elemento de vertices sin ubicacion libre en el shader: se omite");
        continue;
      }
      bool r11g11b10 = false;
      AtributoD3D12 a;
      if (!FormatoAtributoDxgi(formato, EntradaEntera(elemento.uso), (d1 >> 12) & 0x1, (d1 >> 13) & 0x1, a.formato,
                               r11g11b10)) {
        return Rechazar(300 + formato, "formato de vertice todavia no soportado");
      }
      if (r11g11b10) {
        entrada.especializacion |= 0x1;
      }
      uint32_t enlace = 0;
      while (enlace < entrada.enlaces.size() && entrada.enlaces[enlace].ranura != ranura) {
        ++enlace;
      }
      if (enlace == entrada.enlaces.size()) {
        entrada.enlaces.push_back({ranura, zancada});
      } else if (!entrada.enlaces[enlace].zancada) {
        entrada.enlaces[enlace].zancada = zancada;
      }
      if (offset < 0) {
        return Rechazar(24, "offset de vertice negativo");
      }
      a.ubicacion = uint32_t(ubicacion);
      a.enlace = enlace;
      a.offset = uint32_t(offset);
      entrada.atributos.push_back(a);
      entrada.remapeos[ubicacion] = CodigoRemapeo(original, d1 & 0xFFF);
      entrada.conversiones[ubicacion] = a.formato.conversion;
      ubicaciones_usadas |= uint32_t(1) << ubicacion;
    }
    for (const EnlaceD3D12& enlace : entrada.enlaces) {
      if (!enlace.zancada) {
        return Rechazar(25, "stream de vertices sin zancada");
      }
    }
    return true;
  }

  // --- Framing (CalcularEncuadre in nfsmw_nativo_dibujos.cpp) -----------------------------------------------------

  bool CalcularEncuadre(const uint32_t* r, uint32_t vte, bool sin_recorte, uint32_t modo_sc, uint32_t pase_ancho,
                        uint32_t pase_alto, float viewport[6], float ndc[4], int32_t tijera[4]) {
    const float escala_x = (vte & 0x1) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_XSCALE]) : 1.0f;
    float centro_x = (vte & 0x2) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_XOFFSET]) : 0.0f;
    const float escala_y = (vte & 0x4) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_YSCALE]) : 1.0f;
    float centro_y = (vte & 0x8) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_YOFFSET]) : 0.0f;
    const float escala_z = (vte & 0x10) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_ZSCALE]) : 1.0f;
    const float centro_z = (vte & 0x20) ? Flotante(r[gr::XE_GPU_REG_PA_CL_VPORT_ZOFFSET]) : 0.0f;
    const uint32_t ventana = r[gr::XE_GPU_REG_PA_SC_WINDOW_OFFSET];
    const int32_t ventana_x = int32_t((ventana & 0x7FFF) << 17) >> 17;
    const int32_t ventana_y = int32_t(((ventana >> 16) & 0x7FFF) << 17) >> 17;
    if ((modo_sc >> 16) & 0x1) {
      centro_x += float(ventana_x);
      centro_y += float(ventana_y);
    }
    viewport[0] = centro_x - std::abs(escala_x);
    viewport[2] = 2.0f * std::abs(escala_x);
    viewport[1] = centro_y + escala_y;
    viewport[3] = -2.0f * escala_y;
    viewport[4] = std::clamp(centro_z, 0.0f, 1.0f);
    viewport[5] = std::clamp(centro_z + escala_z, 0.0f, 1.0f);
    ndc[0] = 1.0f;
    ndc[1] = 1.0f;
    ndc[2] = 0.0f;
    ndc[3] = 0.0f;
    if (sin_recorte) {
      const float ancho = float(pase_ancho);
      const float alto = float(pase_alto);
      ndc[0] = escala_x * 2.0f / ancho;
      ndc[2] = (centro_x - ancho * 0.5f) * 2.0f / ancho;
      ndc[1] = -escala_y * 2.0f / alto;
      ndc[3] = -(centro_y - alto * 0.5f) * 2.0f / alto;
      viewport[0] = 0.0f;
      viewport[1] = 0.0f;
      viewport[2] = ancho;
      viewport[3] = alto;
    }
    if (viewport[2] < 1.0f || std::abs(viewport[3]) < 1.0f) {
      return false;
    }
    const uint32_t tl = r[gr::XE_GPU_REG_PA_SC_WINDOW_SCISSOR_TL];
    const uint32_t br = r[gr::XE_GPU_REG_PA_SC_WINDOW_SCISSOR_BR];
    int32_t x0 = int32_t(tl & 0x3FFF), y0 = int32_t((tl >> 16) & 0x3FFF);
    int32_t x1 = int32_t(br & 0x3FFF), y1 = int32_t((br >> 16) & 0x3FFF);
    if (!((tl >> 31) & 0x1)) {
      x0 += ventana_x;
      y0 += ventana_y;
      x1 += ventana_x;
      y1 += ventana_y;
    }
    x0 = std::clamp(x0, 0, int32_t(pase_ancho));
    x1 = std::clamp(x1, 0, int32_t(pase_ancho));
    y0 = std::clamp(y0, 0, int32_t(pase_alto));
    y1 = std::clamp(y1, 0, int32_t(pase_alto));
    if (x1 <= x0 || y1 <= y0) {
      return false;
    }
    tijera[0] = x0;
    tijera[1] = y0;
    tijera[2] = x1 - x0;
    tijera[3] = y1 - y0;
    return true;
  }

  // --- Programs ---------------------------------------------------------------------------------------------------

  const d3d12::ShaderHlsl* HlslDe(const EntradaShader& shader, bool vertices, uint64_t salidas) {
    const uint64_t clave = (uint64_t(shader.numero) << 1 | (vertices ? 1 : 0)) ^ (salidas * 0x9E3779B97F4A7C15ull);
    auto it = hlsl_.find(clave);
    if (it == hlsl_.end()) {
      it = hlsl_.emplace(clave, d3d12::ConvertirAHlsl(shader.shader->spirv, vertices, salidas, contexto_->dxbc())).first;
      if (!it->second.ok) {
        REXLOG_ERROR("[nativo] C6 D3D12: el {} n{} no se convierte a HLSL: {}", vertices ? "VS" : "PS", shader.numero,
                     it->second.error);
      }
    }
    return it->second.ok ? &it->second : nullptr;
  }

  // DXIL of `fuente`, compiled once per key. Null (logged) if DXC refuses it.
  const std::vector<uint8_t>* DxilDe(uint64_t clave, const std::string& fuente, bool vertices,
                                     uint32_t especializacion, uint32_t numero) {
    auto it = dxil_.find(clave);
    if (it == dxil_.end()) {
      // The disk cache: the text and the settings of CompiladorDxil::Compilar (change the "v" when its arguments
      // change).
      char ajustes[48];
      std::snprintf(ajustes, sizeof(ajustes), "dibujos v1 %s%s %08X", contexto_->dxbc() ? "dxbc " : "",
                    vertices ? "vs" : "ps", especializacion);
      const uint64_t clave_disco = d3d12::ClaveDxil(fuente, ajustes);
      std::vector<uint8_t> dxil;
      if (const std::vector<uint8_t>* guardado = contexto_->Dxil().Buscar(clave_disco)) {
        dxil = *guardado;
      } else {
        dxil = compilador_.Compilar(fuente, vertices, especializacion);
        if (dxil.empty()) {
          REXLOG_ERROR("[nativo] C6 D3D12: el {} n{} no compila con DXC: {}", vertices ? "VS" : "PS", numero,
                       compilador_.error());
        } else {
          contexto_->Dxil().Guardar(clave_disco, dxil);
          ++shaders_compilados_;
        }
      }
      it = dxil_.emplace(clave, std::move(dxil)).first;
    }
    return it->second.empty() ? nullptr : &it->second;
  }

  const ProgramaD3D12* ProgramaDe(const EntradaShader& vs, const EntradaD3D12& entrada, const EntradaShader* ps,
                                  uint32_t especializacion, uint32_t variantes) {
    const uint64_t partes[5] = {uint64_t(vs.numero), uint64_t(uintptr_t(&entrada)), ps ? ps->numero + 1ull : 0,
                                especializacion, variantes};
    const uint64_t clave = XXH3_64bits(partes, sizeof(partes));
    if (const auto it = programas_.find(clave); it != programas_.end()) {
      return it->second.fallido ? nullptr : &it->second;
    }
    ProgramaD3D12& programa = programas_[clave];
    programa.id = clave;
    const auto antes = std::chrono::steady_clock::now();
    // The PS first: its inputs decide which VS outputs stay.
    const d3d12::ShaderHlsl* hlsl_ps = ps ? HlslDe(*ps, false, ~uint64_t(0)) : nullptr;
    if (ps && !hlsl_ps) {
      Rechazar(50, "un pixel shader no se convierte a HLSL");
      return nullptr;
    }
    const uint64_t salidas = hlsl_ps ? hlsl_ps->ubicaciones : 0;
    const d3d12::ShaderHlsl* hlsl_vs = HlslDe(vs, true, salidas);
    if (!hlsl_vs) {
      Rechazar(51, "un vertex shader no se convierte a HLSL");
      return nullptr;
    }
    std::string fuente_vs = hlsl_vs->fuente;
    if (!ConvertirEntradas(fuente_vs, entrada.conversiones)) {
      Rechazar(55, "un vertex shader no tiene la forma esperada para convertir sus entradas");
      return nullptr;
    }
    const uint64_t partes_vs[4] = {uint64_t(vs.numero), salidas, XXH3_64bits(entrada.conversiones.data(), 16),
                                   especializacion};
    programa.vs = DxilDe(XXH3_64bits(partes_vs, sizeof(partes_vs)) | 1, fuente_vs, true, especializacion, vs.numero);
    if (hlsl_ps) {
      std::string fuente_ps = hlsl_ps->fuente;
      if ((variantes & kVarianteZTemprana) && !ConZTemprana(fuente_ps)) {
        Rechazar(54, "un pixel shader no tiene main()");
        return nullptr;
      }
      const uint64_t partes_ps[3] = {uint64_t(ps->numero), especializacion, variantes};
      programa.ps = DxilDe(XXH3_64bits(partes_ps, sizeof(partes_ps)) & ~uint64_t(1), fuente_ps, false,
                           especializacion, ps->numero);
    }
    if (!programa.vs || (hlsl_ps && !programa.ps)) {
      Rechazar(52, "un shader no compila con DXC");
      return nullptr;
    }
    // Input layout: the fetches, then the zero stream for the inputs the shader reads that they do not give.
    uint64_t dadas = 0;
    for (const AtributoD3D12& a : entrada.atributos) {
      D3D12_INPUT_ELEMENT_DESC e = {};
      e.SemanticName = kSemantica;
      e.SemanticIndex = a.ubicacion;
      e.Format = a.formato.formato;
      e.InputSlot = a.enlace;
      e.AlignedByteOffset = a.offset;
      e.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
      programa.elementos.push_back(e);
      dadas |= uint64_t(1) << a.ubicacion;
    }
    for (uint32_t u = 0; u < 64; ++u) {
      if (!((hlsl_vs->entradas >> u) & 1) || ((dadas >> u) & 1)) continue;
      D3D12_INPUT_ELEMENT_DESC e = {};
      e.SemanticName = kSemantica;
      e.SemanticIndex = u;
      e.Format = !((hlsl_vs->entradas_enteras >> u) & 1)     ? DXGI_FORMAT_R32G32B32A32_FLOAT
                 : ((hlsl_vs->entradas_con_signo >> u) & 1) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                            : DXGI_FORMAT_R32G32B32A32_UINT;
      e.InputSlot = kRanuraVacia;
      e.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
      programa.elementos.push_back(e);
      programa.usa_vacia = true;
    }
    // Stable fingerprint: the DXIL of both stages and the layout (everything but the semantic name pointer, which
    // is always kSemantica).
    {
      std::vector<uint64_t> partes_huella = {d3d12::Huella(programa.vs->data(), programa.vs->size()),
                                             programa.ps ? d3d12::Huella(programa.ps->data(), programa.ps->size()) : 0,
                                             programa.usa_vacia ? 1ull : 0ull};
      for (const D3D12_INPUT_ELEMENT_DESC& e : programa.elementos) {
        partes_huella.push_back(uint64_t(e.SemanticIndex) | uint64_t(e.Format) << 8 | uint64_t(e.InputSlot) << 24 |
                                uint64_t(e.AlignedByteOffset) << 32);
      }
      programa.huella = d3d12::Huella(partes_huella.data(), partes_huella.size() * sizeof(uint64_t));
    }
    programa.fallido = false;
    ++programas_compilados_;
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - antes).count();
    ms_programas_ += ms;
    if (programas_.size() <= 64 || ms > 50.0) {
      REXLOG_INFO("[nativo] C6 D3D12: programa {} (VS n{} PS n{} especializacion {:08X}{}) en {:.1f} ms",
                  programas_.size(), vs.numero, ps ? int(ps->numero) : -1, especializacion,
                  (variantes & kVarianteZTemprana) ? ", Z temprana" : "", ms);
    }
    return &programa;
  }

  ID3D12PipelineState* PsoDe(const ClavePso& clave, const ProgramaD3D12& programa) {
    const uint64_t h = XXH3_64bits(&clave, sizeof(clave));
    if (const auto it = psos_.find(h); it != psos_.end()) {
      return it->second.Get();
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
    desc.pRootSignature = firma_.Get();
    desc.VS = {programa.vs->data(), programa.vs->size()};
    if (programa.ps) {
      desc.PS = {programa.ps->data(), programa.ps->size()};
    }
    // Blending: the same decisions as AplicarMezcla in GLES.
    desc.BlendState.IndependentBlendEnable = TRUE;
    uint32_t num_rtv = 0;
    for (uint32_t i = 0; i < 4; ++i) {
      if (!((clave.presentes >> i) & 1)) continue;
      num_rtv = i + 1;
      const uint32_t m = clave.mezcla[i];
      const uint32_t mascara = (clave.mascaras >> (i * 4)) & 0xF;
      const uint32_t fuente = m & 0x1F, op = (m >> 5) & 0x7, destino = (m >> 8) & 0x1F;
      const uint32_t fuente_a = (m >> 16) & 0x1F, op_a = (m >> 21) & 0x7, destino_a = (m >> 24) & 0x1F;
      const bool color_directo = fuente == 1 && destino == 0 && op == 0;
      const bool alfa_directo = fuente_a == 1 && destino_a == 0 && op_a == 0;
      D3D12_RENDER_TARGET_BLEND_DESC& b = desc.BlendState.RenderTarget[i];
      b.RenderTargetWriteMask = UINT8(mascara);
      b.BlendEnable = ((mascara & 0x7) && !color_directo) || ((mascara & 0x8) && !alfa_directo);
      b.SrcBlend = Factor(fuente, false);
      b.DestBlend = Factor(destino, false);
      b.BlendOp = Operacion(op);
      b.SrcBlendAlpha = Factor(fuente_a, true);
      b.DestBlendAlpha = Factor(destino_a, true);
      b.BlendOpAlpha = Operacion(op_a);
      b.LogicOp = D3D12_LOGIC_OP_NOOP;
    }
    for (uint32_t i = 0; i < num_rtv; ++i) {
      desc.RTVFormats[i] = kFormatoColor;  // the gaps have a null view of the same format and write nothing
    }
    desc.NumRenderTargets = num_rtv;
    desc.SampleMask = UINT_MAX;
    // Rasterizer. PA_SU_SC_MODE_CNTL.face 1 = clockwise front face, as VK_FRONT_FACE_CLOCKWISE in Vulkan: D3D12
    // decides the winding on the same rows (the vertex shaders flip y back), so it needs no inversion (GLES does).
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = (clave.rasterizado & 0x1)   ? D3D12_CULL_MODE_FRONT
                                    : (clave.rasterizado & 0x2) ? D3D12_CULL_MODE_BACK
                                                                : D3D12_CULL_MODE_NONE;
    desc.RasterizerState.FrontCounterClockwise = (clave.rasterizado & 0x4) ? FALSE : TRUE;
    desc.RasterizerState.DepthBias = clave.sesgo_constante;
    desc.RasterizerState.SlopeScaledDepthBias = clave.sesgo_pendiente;
    desc.RasterizerState.DepthClipEnable = TRUE;
    // Depth and stencil (AplicarProfundidad in GLES).
    if (clave.presentes & 0x10) {
      const uint32_t d = clave.profundidad;
      desc.DSVFormat = kVistaProfundidad;
      const bool prueba_z = (d >> 1) & 0x1;
      desc.DepthStencilState.DepthEnable = prueba_z;
      desc.DepthStencilState.DepthWriteMask =
          prueba_z && ((d >> 2) & 0x1) ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
      desc.DepthStencilState.DepthFunc = Comparacion(prueba_z ? (d >> 4) & 0x7 : 7);
      if (d & 0x1) {
        desc.DepthStencilState.StencilEnable = TRUE;
        desc.DepthStencilState.StencilReadMask = UINT8(clave.estencil & 0xFF);
        desc.DepthStencilState.StencilWriteMask = UINT8((clave.estencil >> 8) & 0xFF);
        // Front: compare (8-10), fail (11-13), pass (14-16), depth fail (17-19); back from bit 20 if bit 7.
        D3D12_DEPTH_STENCILOP_DESC& frente = desc.DepthStencilState.FrontFace;
        frente.StencilFunc = Comparacion((d >> 8) & 0x7);
        frente.StencilFailOp = kOperacionesEstencil[(d >> 11) & 0x7];
        frente.StencilPassOp = kOperacionesEstencil[(d >> 14) & 0x7];
        frente.StencilDepthFailOp = kOperacionesEstencil[(d >> 17) & 0x7];
        D3D12_DEPTH_STENCILOP_DESC& dorso = desc.DepthStencilState.BackFace;
        if ((d >> 7) & 0x1) {
          dorso.StencilFunc = Comparacion((d >> 20) & 0x7);
          dorso.StencilFailOp = kOperacionesEstencil[(d >> 23) & 0x7];
          dorso.StencilPassOp = kOperacionesEstencil[(d >> 26) & 0x7];
          dorso.StencilDepthFailOp = kOperacionesEstencil[(d >> 29) & 0x7];
        } else {
          dorso = frente;
        }
      }
    }
    desc.InputLayout = {programa.elementos.data(), UINT(programa.elementos.size())};
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE((clave.topologia >> 8) & 0xFF);
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE(clave.topologia & 0xFF);
    desc.SampleDesc.Count = 1;
    // Name in the pipeline library: the key with the stable fingerprint of the program instead of its id (ClavePso
    // has no padding), plus the root signature (fixed in this code: bump CachePipelines::kVersion if it changes).
    ClavePso estable = clave;
    estable.programa = programa.huella;
    const auto antes = std::chrono::steady_clock::now();
    HRESULT hr = S_OK;
    ComPtr<ID3D12PipelineState> pso = contexto_->Pipelines().Crear(desc, d3d12::Huella(&estable, sizeof(estable)), &hr);
    if (!pso) {
      REXLOG_ERROR("[nativo] C6 D3D12: no se pudo crear un pipeline ({:#x}; destinos {:X}, profundidad {:08X}, "
                   "topologia {:X}, {} entradas)",
                   uint32_t(hr), clave.presentes, clave.profundidad, clave.topologia, programa.elementos.size());
      Rechazar(53, "un pipeline no se crea");
    }
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - antes).count();
    if (psos_.size() < 32 || ms > 50.0) {
      REXLOG_INFO("[nativo] C6 D3D12: pipeline {} en {:.1f} ms", psos_.size() + 1, ms);
    }
    return psos_.emplace(h, std::move(pso)).first->second.Get();
  }

  // --- Texture resources -------------------------------------------------------------------------------------

  void Transicion(TexturaD3D12& t, D3D12_RESOURCE_STATES estado) {
    if (t.estado == estado) {
      return;
    }
    D3D12_RESOURCE_BARRIER barrera = {};
    barrera.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrera.Transition.pResource = t.recurso.Get();
    barrera.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrera.Transition.StateBefore = t.estado;
    barrera.Transition.StateAfter = estado;
    contexto_->Abrir()->ResourceBarrier(1, &barrera);
    t.estado = estado;
  }

  void Soltar(TexturaD3D12& t) {
    for (const auto& [swizzle, vista] : t.vistas) {
      contexto_->Srv().Liberar(vista);
    }
    t.vistas.clear();
    contexto_->Diferir(std::move(t.recurso));
  }

  bool CrearRecurso(TexturaD3D12& t, uint32_t dimension, DXGI_FORMAT formato, uint32_t ancho, uint32_t alto,
                    uint32_t fondo, uint32_t niveles) {
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = dimension == 1 ? D3D12_RESOURCE_DIMENSION_TEXTURE3D : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = ancho;
    desc.Height = alto;
    desc.DepthOrArraySize = UINT16(dimension == 1 ? fondo : dimension == 2 ? 6 : 1);
    desc.MipLevels = UINT16(niveles);
    desc.Format = formato;
    desc.SampleDesc.Count = 1;
    D3D12_HEAP_PROPERTIES monton = {};
    monton.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(contexto_->dispositivo()->CreateCommittedResource(&monton,
                                                                 contexto_->provider().GetHeapFlagCreateNotZeroed(),
                                                                 &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                                 IID_PPV_ARGS(&t.recurso)))) {
      return false;
    }
    t.estado = D3D12_RESOURCE_STATE_COPY_DEST;
    t.formato = formato;
    t.dimension = dimension;
    t.ancho = ancho;
    t.alto = alto;
    t.niveles = niveles;
    return true;
  }

  /*
   * Uploads every subresource of `t` from `datos`, laid out as LeerDatosTextura leaves it: level n at
   * desplazamientos[n], its layers (or 3D slices) one after another, rows of `bloque`-texel blocks of `bytes`
   * bytes. Recorded into the open list through the upload pool.
   */
  bool SubirSubrecursos(TexturaD3D12& t, const uint8_t* datos, const std::array<uint32_t, 16>& desplazamientos,
                        uint32_t bytes, uint32_t bloque, uint32_t capas, uint32_t cortes, uint32_t ancho,
                        uint32_t alto) {
    ID3D12Device* dispositivo = contexto_->dispositivo();
    const D3D12_RESOURCE_DESC desc = t.recurso->GetDesc();
    const uint32_t subrecursos = t.niveles * capas;
    huellas_.resize(subrecursos);
    filas_.resize(subrecursos);
    bytes_fila_.resize(subrecursos);
    UINT64 total = 0;
    dispositivo->GetCopyableFootprints(&desc, 0, subrecursos, 0, huellas_.data(), filas_.data(), bytes_fila_.data(),
                                       &total);
    D3D12_GPU_VIRTUAL_ADDRESS gpu;
    ID3D12Resource* bufer = nullptr;
    size_t desplazamiento = 0;
    uint8_t* mapa = contexto_->Subir(size_t(total), D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, gpu, &bufer,
                                     &desplazamiento);
    if (!mapa) {
      return false;
    }
    Transicion(t, D3D12_RESOURCE_STATE_COPY_DEST);
    ID3D12GraphicsCommandList* lista = contexto_->Abrir();
    for (uint32_t s = 0; s < subrecursos; ++s) {
      const uint32_t n = s % t.niveles;
      const uint32_t c = s / t.niveles;
      const uint32_t bx = (std::max(ancho >> n, 1u) + bloque - 1) / bloque;
      const uint32_t by = (std::max(alto >> n, 1u) + bloque - 1) / bloque;
      const size_t fila = size_t(bx) * bytes;
      const size_t bytes_capa = fila * by * cortes;
      const uint8_t* origen = datos + desplazamientos[n] + bytes_capa * c;
      const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& h = huellas_[s];
      const size_t copia = std::min<size_t>(fila, size_t(bytes_fila_[s]));
      const uint32_t filas = std::min<uint32_t>(by, filas_[s]);
      for (uint32_t z = 0; z < cortes; ++z) {
        for (uint32_t y = 0; y < filas; ++y) {
          std::memcpy(mapa + h.Offset + (size_t(z) * filas_[s] + y) * h.Footprint.RowPitch,
                      origen + (size_t(z) * by + y) * fila, copia);
        }
      }
      D3D12_TEXTURE_COPY_LOCATION destino = {};
      destino.pResource = t.recurso.Get();
      destino.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      destino.SubresourceIndex = s;
      D3D12_TEXTURE_COPY_LOCATION fuente = {};
      fuente.pResource = bufer;
      fuente.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      fuente.PlacedFootprint = h;
      fuente.PlacedFootprint.Offset += desplazamiento;
      lista->CopyTextureRegion(&destino, 0, 0, 0, &fuente, nullptr);
    }
    bytes_subidos_ += size_t(total);
    return true;
  }

  // The view of `t` with that swizzle (created the first time), in the context's CPU heap.
  D3D12_CPU_DESCRIPTOR_HANDLE VistaTextura(TexturaD3D12& t, uint32_t swizzle) {
    for (const auto& [sw, vista] : t.vistas) {
      if (sw == swizzle) return vista;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE vista = contexto_->Srv().Reservar();
    if (!vista.ptr) return vista;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
    desc.Format = t.formato;
    desc.Shader4ComponentMapping = Mapeo(swizzle);
    if (t.dimension == 1) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
      desc.Texture3D.MipLevels = t.niveles;
    } else if (t.dimension == 2) {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
      desc.TextureCube.MipLevels = t.niveles;
    } else {
      desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
      desc.Texture2D.MipLevels = t.niveles;
    }
    contexto_->dispositivo()->CreateShaderResourceView(t.recurso.Get(), &desc, vista);
    t.vistas.emplace_back(swizzle, vista);
    return vista;
  }

  // The view of a C2 image (render target copy) with that swizzle.
  D3D12_CPU_DESCRIPTOR_HANDLE VistaImagen(const ImagenD3D12& imagen, uint32_t swizzle) {
    for (const auto& [sw, vista] : imagen.vistas_lectura) {
      if (sw == swizzle) return vista;
    }
    D3D12_CPU_DESCRIPTOR_HANDLE vista = contexto_->Srv().Reservar();
    if (!vista.ptr) return vista;
    D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
    desc.Format = imagen.profundidad ? kLecturaProfundidad : kFormatoColor;
    desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    desc.Shader4ComponentMapping = Mapeo(swizzle);
    desc.Texture2D.MipLevels = 1;
    contexto_->dispositivo()->CreateShaderResourceView(imagen.recurso.Get(), &desc, vista);
    imagen.vistas_lectura.emplace_back(swizzle, vista);
    return vista;
  }

  // --- Texture eviction (ExpulsarTexturasSiHaceFalta in nfsmw_nativo_dibujos.cpp) -------------------------------

  static constexpr uint64_t kFotogramasSinUsoParaSoltar = 120;
  static constexpr uint32_t kSoltarPorFotograma = 8;

  void ExpulsarTexturasSiHaceFalta() {
    const int32_t mb = REXCVAR_GET(nfsmw_nativo_texturas_mb_max);
    const uint64_t limite = uint64_t(mb > 0 ? mb : 1024) << 20;
    if (bytes_texturas_ <= limite / 4 * 3) {
      return;
    }
    const bool por_encima = bytes_texturas_ > limite && fotograma_ >= intento_expulsion_ + 60;
    if (por_encima) {
      intento_expulsion_ = fotograma_;
    }
    std::vector<std::pair<uint64_t, uint64_t>> frias;  // (last use, key)
    for (const auto& [clave, t] : texturas_) {
      if (t.ultimo_uso + kFotogramasSinUsoParaSoltar < fotograma_) {
        frias.emplace_back(t.ultimo_uso, clave);
      }
    }
    if (frias.empty()) {
      return;
    }
    std::sort(frias.begin(), frias.end());
    const uint64_t objetivo = limite / 4 * 3;
    size_t soltadas = 0;
    uint64_t bytes_soltados = 0;
    for (const auto& [uso, clave] : frias) {
      if (por_encima ? bytes_texturas_ <= objetivo : soltadas >= kSoltarPorFotograma) {
        break;
      }
      auto it = texturas_.find(clave);
      if (it == texturas_.end()) {
        continue;
      }
      bytes_texturas_ -= std::min(bytes_texturas_, it->second.bytes);
      bytes_soltados += it->second.bytes;
      Soltar(it->second);
      ++generacion_texturas_;
      texturas_.erase(it);
      ++soltadas;
    }
    if (soltadas) {
      // The previous table may hold a view of a released texture: it is not reused.
      tabla_envio_ = UINT64_MAX;
      texturas_soltadas_ += soltadas;
      if (por_encima || (texturas_soltadas_ & 1023) < soltadas) {
        REXLOG_INFO("[nativo] C3 D3D12: {} texturas soltadas ({} MB){}; quedan {} ({} MB de {} MB)", soltadas,
                    bytes_soltados >> 20, por_encima ? " por encima del limite" : "", texturas_.size(),
                    bytes_texturas_ >> 20, limite >> 20);
      }
    }
  }

  // --- Textures (PrepararTextura) -------------------------------------------------------------------------------

  void PrepararTextura(const uint32_t* f, TexturaDeRegistro& salida) {
    salida = TexturaDeRegistro{};
    if ((f[0] & 0x3) != uint32_t(xenos::FetchConstantType::kTexture)) {
      return;
    }
    const uint32_t dimension = (f[5] >> 9) & 0x3;
    const uint32_t swizzle = (f[3] >> 1) & 0xFFF;
    const uint32_t base = ((f[1] >> 12) << 12) & 0x1FFFFFFF;
    if (dimension == uint32_t(xenos::DataDimension::k2DOrStacked)) {
      if (ImagenD3D12* resuelta = destinos_->TexturaResuelta(base)) {
        if (base == nfsmw::reflejo_demanda::kDireccion) {
          nfsmw::reflejo_demanda::AnotarLectura();  // nfsmw_reflejo_bajo_demanda
        }
        // Depth (k_24_8): depth in R, distributed by the swizzle, unfiltered. Color: with copy_dest_swap the swap
        // goes into the view (the copy is image to image and does not swap them).
        const uint32_t sw = Swizzle(swizzle, resuelta->profundidad ? kSwizzleTexRRRR
                                             : resuelta->intercambio_rb ? kSwizzleTexBGRA
                                                                        : kSwizzleTexRGBA);
        destinos_->Transicion(*resuelta, kEstadoLectura);
        salida.vista = VistaImagen(*resuelta, sw);
        salida.dimension = 0;
        salida.ancho = resuelta->ancho;
        salida.alto = resuelta->alto;
        salida.muestreador = MuestreadorDe(f, resuelta->profundidad);
        return;
      }
    }
    // The same fetch constant sampled again in this frame gives the same texture, view and sampler: the
    // texture's content is checked at most once per frame (t.fotograma), so the second time nothing is uploaded.
    // Without this cache, describing the texture, looking it up and finding its sampler and view again took ~8 %
    // of the ring thread on the Xbox One (most draws repeat the textures of earlier ones).
    TexturaRapida& rapida = rapidas_[RanuraRapida(f)];
    if (rapida.fotograma == fotograma_ && rapida.generacion == generacion_texturas_ &&
        std::memcmp(rapida.f, f, sizeof(rapida.f)) == 0) {
      Transicion(*rapida.t, kEstadoLectura);
      salida = rapida.salida;
      return;
    }
    DescripcionTextura d;
    if (!DescribirTextura(f, mipmaps_, d)) {
      Avisar(30, "textura no soportada (1D, formato o fuera de memoria): se usa una vacia");
      return;
    }
    // The game's dynamic cubemap: C2 resolves its faces to those same addresses; they are copied to the cube's
    // faces once per frame.
    if (d.dimension == DescripcionTextura::kCubo) {
      std::array<ImagenD3D12*, 6> caras{};
      bool resueltas = true;
      for (uint32_t c = 0; c < 6 && resueltas; ++c) {
        caras[c] = destinos_->TexturaResuelta(uint32_t((uint64_t(base) + c * d.zancada_cara) & 0x1FFFFFFF));
        resueltas = caras[c] && !caras[c]->profundidad && caras[c]->ancho >= d.ancho && caras[c]->alto >= d.alto;
      }
      if (resueltas) {
        const uint32_t claves_cubo[5] = {f[0] & 0xFFC003FC, f[1], f[2], (f[4] >> 2) & 0xFF, f[5] >> 9};
        const uint64_t clave = XXH3_64bits(claves_cubo, sizeof(claves_cubo)) ^ 0x9E3779B97F4A7C15ull;
        TexturaD3D12& t = texturas_[clave];
        if (!t.recurso) {
          if (!CrearRecurso(t, 2, kFormatoColor, d.ancho, d.alto, 1, 1)) {
            ++generacion_texturas_;
            texturas_.erase(clave);
            Avisar(32, "no se pudo crear una textura");
            return;
          }
          t.preparada = true;
          t.bytes = uint64_t(d.ancho) * d.alto * 4 * 6;
          bytes_texturas_ += t.bytes;
        }
        t.ultimo_uso = fotograma_;
        if (t.fotograma != fotograma_) {
          t.fotograma = fotograma_;
          ID3D12GraphicsCommandList* lista = contexto_->Abrir();
          Transicion(t, D3D12_RESOURCE_STATE_COPY_DEST);
          for (uint32_t c = 0; c < 6; ++c) {
            destinos_->Transicion(*caras[c], D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION destino = {};
            destino.pResource = t.recurso.Get();
            destino.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destino.SubresourceIndex = c;
            D3D12_TEXTURE_COPY_LOCATION fuente = {};
            fuente.pResource = caras[c]->recurso.Get();
            fuente.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            const D3D12_BOX caja = {0, 0, 0, d.ancho, d.alto, 1};
            lista->CopyTextureRegion(&destino, 0, 0, 0, &fuente, &caja);
          }
        }
        Transicion(t, kEstadoLectura);
        salida.vista = VistaTextura(t, Swizzle(swizzle, caras[0]->intercambio_rb ? kSwizzleTexBGRA : kSwizzleTexRGBA));
        salida.dimension = 2;
        salida.ancho = t.ancho;
        salida.alto = t.alto;
        salida.muestreador = MuestreadorDe(f, false);
        return;
      }
    }
    const uint32_t claves_textura[5] = {f[0] & 0xFFC003FC, f[1], f[2], (f[4] >> 2) & 0xFF, f[5] >> 9};
    const uint64_t clave = XXH3_64bits(claves_textura, sizeof(claves_textura));
    TexturaD3D12& t = texturas_[clave];
    const uint32_t dim = d.dimension == DescripcionTextura::kCubo ? 2 : d.dimension == DescripcionTextura::k3D ? 1 : 0;
    if (!t.recurso) {
      const uint32_t niveles = dim == 1 ? 1 : d.niveles;
      if (!CrearRecurso(t, dim, FormatoDxgi(d.tf.clase), d.ancho_host, d.alto_host, std::max(d.fondo, 1u), niveles)) {
        ++generacion_texturas_;
        texturas_.erase(clave);
        Avisar(32, "no se pudo crear una textura");
        return;
      }
      t.bytes = 0;
      for (uint32_t n = 0; n < niveles; ++n) {
        const uint32_t bx = (std::max(d.ancho_host >> n, 1u) + d.tf.bloque - 1) / d.tf.bloque;
        const uint32_t by = (std::max(d.alto_host >> n, 1u) + d.tf.bloque - 1) / d.tf.bloque;
        t.bytes += uint64_t(bx) * by * d.tf.bytes * d.capas * std::max(d.fondo, 1u);
      }
      bytes_texturas_ += t.bytes;
      if (texturas_.size() <= 48) {
        REXLOG_INFO("[nativo] C3 D3D12: textura {:08X} {}x{}{} formato {} {}; niveles {}", uint32_t(d.dir_base),
                    d.ancho, d.alto, d.fondo ? fmt::format("x{}", d.fondo) : std::string(), d.formato,
                    dim == 2 ? "(cubo)" : dim == 1 ? "(3D)" : "", niveles);
      }
    }
    t.ultimo_uso = fotograma_;
    salida.dimension = dim;
    salida.ancho = t.ancho;
    salida.alto = t.alto;
    salida.muestreador = MuestreadorDe(f, false);
    // Textures that do not change are checked less and less often (down to every 32 frames); those that change
    // (videos) go back to every frame.
    if (t.fotograma != fotograma_ && !(t.preparada && fotograma_ < t.siguiente)) {
      t.fotograma = fotograma_;
      const uint8_t* fisica = memoria_->TranslatePhysical(0);
      uint64_t huella = XXH3_64bits(fisica + d.dir_base, size_t(d.extension));
      if (d.extension_mips) {
        huella = XXH3_64bits_withSeed(fisica + d.dir_mips, size_t(d.extension_mips), huella);
      }
      if (t.preparada && huella == t.huella) {
        t.intervalo = std::min<uint32_t>(t.intervalo * 2, 32);
        t.siguiente = fotograma_ + t.intervalo + (t.intervalo == 32 ? (clave >> 7) & 7 : 0);
      } else {
        t.huella = huella;
        t.intervalo = 1;
        t.siguiente = fotograma_ + 1;
        std::array<uint32_t, 16> desplazamientos{};
        if (!LeerDatosTextura(fisica, d, false, datos_, desplazamientos, temporal_)) {
          Avisar(33, "textura fuera de la memoria o BC invalida");
        } else if (SubirSubrecursos(t, datos_.data(), desplazamientos, d.tf.bytes, d.tf.bloque, dim == 1 ? 1 : d.capas,
                                    dim == 1 ? std::max(d.fondo, 1u) : 1, d.ancho_host, d.alto_host)) {
          t.preparada = true;
          ++subidas_textura_;
        } else {
          Avisar(34, "no hay bufer de subida para una textura");
        }
      }
    }
    if (!t.preparada) {
      salida = TexturaDeRegistro{};  // never uploaded: the empty texture
      return;
    }
    Transicion(t, kEstadoLectura);
    salida.vista = VistaTextura(t, Swizzle(swizzle, d.tf.swizzle_host));
    if (salida.vista.ptr) {
      std::memcpy(rapida.f, f, sizeof(rapida.f));
      rapida.fotograma = fotograma_;
      rapida.generacion = generacion_texturas_;
      rapida.t = &t;
      rapida.salida = salida;
    }
  }

  static uint32_t RanuraRapida(const uint32_t* f) {
    uint64_t h = (uint64_t(f[0]) ^ (uint64_t(f[1]) << 32)) * 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t(f[2]) ^ (uint64_t(f[3]) << 32) ^ (uint64_t(f[4]) << 16) ^ f[5]) * 0xC2B2AE3D27D4EB4Full;
    return uint32_t(h >> (64 - kBitsRapidas));
  }

  // RanuraSampler: filters, addressing, mip levels and border from the fetch constant. `puntual`: no filtering
  // (depth textures).
  uint32_t MuestreadorDe(const uint32_t* f, bool puntual) {
    const uint32_t campo_filtros = (f[3] >> 19) & 0xFFF;  // mag in 0-1, min in 2-3, mip in 4-5
    const uint32_t campo_mips = (f[4] >> 2) & 0xFF;       // minimum in 0-3, maximum in 4-7
    const uint64_t clave = ((f[0] >> 10) & 0x1FF) | (uint64_t(campo_filtros) << 9) | (uint64_t(campo_mips) << 21) |
                           (uint64_t(f[5] & 0x3) << 29) | (puntual ? uint64_t(1) << 31 : 0) |
                           (uint64_t(anisotropico_) << 32);
    if (const auto it = muestreadores_.find(clave); it != muestreadores_.end()) {
      return it->second;
    }
    const auto modo = [](uint32_t valor) {
      switch (valor & 0x7) {
        case 0: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        case 1: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        case 2:
        case 4: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        case 6: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        default: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
      }
    };
    const bool mag_lineal = ((f[3] >> 19) & 0x3) == 1 && !puntual;
    const bool min_lineal = ((f[3] >> 21) & 0x3) == 1 && !puntual;
    const uint32_t mip = (campo_filtros >> 4) & 0x3;
    const bool mip_lineal = mip == 1 && !puntual;
    D3D12_SAMPLER_DESC s = {};
    const float lod_min = float(campo_mips & 0xF);
    const float lod_max = mip == 2 ? lod_min + 0.25f : std::max(lod_min, float((f[4] >> 6) & 0xF));
    if (anisotropico_ > 1 && min_lineal && mip_lineal && lod_max > lod_min) {
      s.Filter = D3D12_FILTER_ANISOTROPIC;
      s.MaxAnisotropy = UINT(anisotropico_);
    } else {
      const auto tipo = [](bool lineal) { return lineal ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT; };
      s.Filter = D3D12_ENCODE_BASIC_FILTER(tipo(min_lineal), tipo(mag_lineal), tipo(mip_lineal),
                                           D3D12_FILTER_REDUCTION_TYPE_STANDARD);
      s.MaxAnisotropy = 1;
    }
    s.AddressU = modo(f[0] >> 10);
    s.AddressV = modo(f[0] >> 13);
    s.AddressW = modo(f[0] >> 16);
    s.MinLOD = lod_min;
    s.MaxLOD = lod_max;
    s.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    const float borde = (f[5] & 0x3) == 1 ? 1.0f : 0.0f;
    s.BorderColor[0] = s.BorderColor[1] = s.BorderColor[2] = s.BorderColor[3] = borde;
    const uint32_t indice = contexto_->Muestreador(s);
    muestreadores_.emplace(clave, indice);
    return indice;
  }

  d3d12::ContextoD3D12* contexto_;
  rex::memory::Memory* memoria_;
  ContextoDestinosD3D12* destinos_;
  d3d12::CompiladorDxil compilador_;
  ComPtr<ID3D12RootSignature> firma_;
  D3D12_CPU_DESCRIPTOR_HANDLE rtv_nulo_ = {};
  ComPtr<ID3D12Resource> ceros_;
  std::array<TexturaD3D12, 3> vacias_;
  std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 3> vistas_vacias_{};
  EstadoAplicado estado_;

  // Settings read once per frame.
  bool sin_desenfoque_ = true;
  bool pcf_barato_ = false;
  bool mipmaps_ = true;
  int32_t anisotropico_ = 0;
  int32_t sombras_sesgo_pendiente_ = 0;
  int32_t sombras_sesgo_constante_ = 0;
  bool dedupe_ = true;
  bool sin_vegetacion_ = true;
  bool saltar_invisibles_ = true;
  bool z_temprana_ = true;
  bool medir_visibilidad_ = false;
  uint64_t fotograma_ = 0;

  // Vertex input.
  std::unordered_map<uint64_t, EntradaD3D12> entradas_;
  const EntradaD3D12* entrada_actual_ = nullptr;
  uint64_t entrada_generacion_ = UINT64_MAX;
  const EntradaShader* entrada_vs_ = nullptr;
  std::vector<uint32_t> indices_;
  std::vector<uint32_t> convertidos_;
  // Vertex copies of this submission (nfsmw_nativo_dedupe_vertices): guest range -> upload address.
  TablaCopias copias_;
  uint32_t sincronizacion_copias_ = 0;
  uint64_t envio_copias_ = UINT64_MAX;

  // The previous draw's descriptor table.
  uint64_t tabla_envio_ = UINT64_MAX;
  uint32_t tabla_cuenta_ = 0;
  std::array<D3D12_CPU_DESCRIPTOR_HANDLE, kVaciasEnTabla + 16> tabla_fuentes_{};
  D3D12_GPU_DESCRIPTOR_HANDLE tabla_gpu_ = {};

  // Constants in the upload pool, reused within their submission.
  uint64_t constantes_vs_generacion_ = UINT64_MAX;
  uint64_t constantes_vs_envio_ = UINT64_MAX;
  D3D12_GPU_VIRTUAL_ADDRESS constantes_vs_ = 0;
  uint32_t constantes_vs_bytes_ = 0;  // how much of that block was copied
  uint64_t constantes_ps_generacion_ = UINT64_MAX;
  uint64_t constantes_ps_envio_ = UINT64_MAX;
  D3D12_GPU_VIRTUAL_ADDRESS constantes_ps_ = 0;
  uint32_t constantes_ps_bytes_ = 0;
  uint32_t compartidas_previas_[kPalabrasCompartidas] = {};
  uint64_t compartidas_envio_ = UINT64_MAX;
  D3D12_GPU_VIRTUAL_ADDRESS compartidas_gpu_ = 0;

  // Programs, pipelines, textures and samplers.
  std::unordered_map<uint64_t, d3d12::ShaderHlsl> hlsl_;
  std::unordered_map<uint64_t, std::vector<uint8_t>> dxil_;
  std::unordered_map<uint64_t, ProgramaD3D12> programas_;
  std::unordered_map<uint64_t, ComPtr<ID3D12PipelineState>> psos_;
  std::unordered_map<uint64_t, TexturaD3D12> texturas_;
  // PrepararTextura's per-frame cache, by fetch constant (direct-mapped). generacion_texturas_ changes when a
  // texture is released or the settings are read again: then every entry is stale.
  struct TexturaRapida {
    uint32_t f[6] = {};
    uint64_t fotograma = UINT64_MAX;
    uint64_t generacion = 0;
    TexturaD3D12* t = nullptr;
    TexturaDeRegistro salida;
  };
  static constexpr uint32_t kBitsRapidas = 7;
  std::array<TexturaRapida, 1u << kBitsRapidas> rapidas_{};
  uint64_t generacion_texturas_ = 1;
  std::unordered_map<uint64_t, uint32_t> muestreadores_;
  std::vector<uint8_t> datos_;
  std::vector<uint8_t> temporal_;
  std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> huellas_;
  std::vector<UINT> filas_;
  std::vector<UINT64> bytes_fila_;
  uint64_t bytes_texturas_ = 0;
  uint64_t intento_expulsion_ = 0;
  uint64_t texturas_soltadas_ = 0;

  // Counters.
  uint64_t dibujados_ = 0;
  uint64_t rechazados_ = 0;
  uint64_t subidas_textura_ = 0;
  uint64_t bytes_subidos_ = 0;
  uint64_t bytes_vertices_ = 0;
  uint64_t bytes_indices_ = 0;
  double ms_programas_ = 0.0;
  uint64_t programas_compilados_ = 0;
  uint64_t shaders_compilados_ = 0;  // with DXC (the rest came from the disk cache)
  uint64_t saltados_vegetacion_ = 0;
  uint64_t saltados_invisibles_ = 0;
  uint64_t dibujos_z_temprana_ = 0;
  uint64_t aciertos_dedupe_ = 0;
  uint64_t bytes_dedupe_ = 0;
  uint64_t envios_llenos_ = 0;
  // nfsmw_nativo_d3d12_copias_hilos, and its report every 10 s.
  CopiasEnHilos copiadores_;
  uint32_t minimo_bytes_hilo_ = 512;  // nfsmw_nativo_d3d12_copias_minimo
  std::chrono::steady_clock::time_point informe_copias_{};
  std::array<uint64_t, 5> copias_previas_{};
  // Stage stopwatch ("C6 etapas").
  uint32_t cronometro_contador_ = 0;
  bool cronometrar_ = false;
  std::chrono::steady_clock::time_point marca_{};
  std::array<uint64_t, kEtapasD3D12> etapas_dibujo_{};
  std::array<uint64_t, kEtapasD3D12> etapas_ns_{};
  uint64_t dibujados_cronometrados_ = 0;
  std::unordered_map<uint32_t, uint64_t> causas_;
  std::unordered_set<uint32_t> avisados_;
};

}  // namespace

std::unique_ptr<DibujosD3D12> DibujosD3D12::Crear(nfsmw::d3d12::ContextoD3D12* contexto, rex::memory::Memory* memoria,
                                                  ContextoDestinosD3D12* destinos) {
  if (!contexto || !memoria || !destinos) {
    return nullptr;
  }
  auto dibujos = std::make_unique<DibujosD3D12Impl>(contexto, memoria, destinos);
  if (!dibujos->Inicializar()) {
    return nullptr;
  }
  return dibujos;
}

}  // namespace nfsmw::nativo
