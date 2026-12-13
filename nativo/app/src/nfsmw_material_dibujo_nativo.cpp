// nfsmw - material of each draw (sub_82451558) in native code.
//
// WHAT IT IS (PowerPC read instruction by instruction in nfsmw_recomp.67.cpp:16612-17808)
//   Called by the thread that runs the frames (Main XThread) for each draw with a material: from 8245_2730
//   (the draw glue) and one other site. r3 = the effect (this), r4 = an array of the five texture entries of
//   the draw, r5 = flags. 288-byte frame.
//   1. Cache: the effect, the flags and the five entries are compared with the ones of the previous call
//      (0x82A2D174..0x82A2D18C) and stored there. If nothing changed, or the first texture has no data
//      ([[[r4]]+24] == 0), it returns.
//   2. The five textures: for each one with data and a parameter in the effect description ([this+12] + 112,
//      380, 244, 504, 384), the texture handle is written (8244_F2E0) and the sampler is set (8244_F1F0,
//      which reads the sampler counter at r1+80 and increments it). Two "integer as float" parameters
//      (8244_9618) say whether the second texture is used and whether it is the same as the first. The fifth
//      texture, when it is the same entry as the first one, is replaced by a fixed one (8245_0F88).
//   3. Parameter +452 (a global byte) and, if it is set, the per-draw material parameters (8245_11E8).
//   4. Two float parameters (+436 and +328) with fixed constants (8244_9360).
//   5. Render states through the device's function table ([0x82A2CF60] + 308, 192, 196, 200, 156, 152, 144,
//      168, 172): alpha test reference, alpha test on/off with its function, blending on/off and its
//      factors (a switch over the entry's byte 86), and two globals that mirror them.
//   6. If the description has +536: a texture offset vector (8244_9988) computed from the entry: zero, from
//      two 16-bit integers (byte 82 == 3), from a scroll speed and the game time (with 8243_AF58 and
//      8243_B020 when the two globals 0x82A2D154/58 are 0) or from a division; and if it has +540, a 4x4
//      matrix with that offset (8244_9C00).
//
// WHY NATIVE
//   Stack sampling on the console (build 0.1.345.1381, race): 3.2 % of a core of the Main XThread in its own
//   code, of which a fifth sits on two loads that miss in cache: the chain [r4] -> [entry] -> [+24] of the
//   first texture, read right after the cache comparison. The recompiled code reads guest memory through
//   volatile pointers, so the compiler cannot move any load earlier, and the processor waits for that chain
//   before it reaches the other four. Here the five chains and the effect description are requested in
//   advance (cache hints with no side effects) as soon as the cache says the call goes on, and guest memory
//   is read without volatile. The rest is the same code: the PowerPC registers stay in the context
//   (declared __restrict, as in the generated code), with the same values at every call.
//
// WHY IT IS IDENTICAL
//   - The same statements as the generated code, in the same order: the same reads and writes of guest
//     memory (the three stfd of the prologue, which store the zeroed locals f29-f31, the back link, the
//     cache, the stack slots at r1+80..172 and the globals 0x828FCC48, 0x8290DB94 and 0x8290DB98), the same
//     64-bit register values (sign extensions of lis included), the same floating point expressions with
//     the same FPCR (disableFlushMode at the same places), and the same calls with the same lr.
//   - What is requested in advance is only a hint (__builtin_prefetch: it reads nothing and cannot fault).
//     The values are read again at the place where the original reads them.
//   - Indirect calls use the generated code's macro (nfsmw_pch.h), with the same dispatch.
//
// SELF-CHECKING GUARD (cvar nfsmw_material_dibujo_nativo; project rule)
//   The original calls functions with effects (the writers, the render states, 8244_F1F0 increments the
//   counter on the stack), so it cannot run twice. As in nfsmw_efecto_pasada_nativo.cpp: the native version
//   and a literal copy of the original (tools/copia_literal.py) both run dry, with the calls replaced by a
//   recorder that logs r0-r13, lr, f0-f13, v0-v13, FPCR, the last indirect call and a checksum of the
//   written memory, and then dirties the volatiles the way a called function would. 8245_0F88 (whose r3
//   is read afterwards) returns, in the dry run, the pointer it keeps at 0x82A2D160; if that is still 0,
//   the call is not compared. Each dry run is undone; calls, exit state and memory are compared byte by
//   byte, and then the original runs for real (its state is always kept). When: the first kComprobaciones
//   calls, the first kMinimoRaro of each rare path and then 1 of every kPeriodo. A difference writes
//   "[material_dibujo] DIFERENCIA" (REXLOG_ERROR) and turns the native version off for the session.
//   Measured in the same session: 1 in 16 native calls is timed and 1 in 512 goes through the timed
//   original; the "[material_dibujo]" line every 10 s gives the us per call of both and the saving in ms/s.

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include "nfsmw_informe_diferido.h"
#include <rex/platform.h>
// The generated code's macros (REX_RAW_ADDR, REX_CALL_INDIRECT_FUNC...): the native version dispatches indirect
// calls exactly like the original and the guard's literal copy compiles as is.
#include "generated/default/nfsmw_pch.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

REXCVAR_DEFINE_BOOL(nfsmw_material_dibujo_nativo, true, "NFSMW",
                    "Material de cada dibujo (sub_82451558: texturas, estados de render y desplazamiento de textura) en "
                    "nativo, identico. Se comprueba en seco contra una copia literal de la original (las primeras "
                    "20.000 llamadas, las primeras 2.000 de cada camino raro y despues 1 de cada 4096) y se apaga sola "
                    "si difiere; false = la original")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_82451558);  // la original
// The writers and 8245_11E8 have hooks (nfsmw_material_nativo.cpp): they are called by name, like the original.
REX_EXTERN(sub_8244F2E0);
REX_EXTERN(sub_82449618);
REX_EXTERN(sub_82449360);
REX_EXTERN(sub_82449988);
REX_EXTERN(sub_82449C00);
REX_EXTERN(sub_824511E8);
// The ones without a hook: the originals, called directly. The name is assembled from parts on purpose:
// tools/llamadas_directas.py treats any address that appears whole in app/src as hooked, and its calls from the
// rest of the game must remain direct.
#define NFSMW_MD_UNIR_(a, b) a##b
#define NFSMW_MD_MUESTREO NFSMW_MD_UNIR_(__imp__sub_8244, F1F0)
#define NFSMW_MD_FIJA NFSMW_MD_UNIR_(__imp__sub_8245, 0F88)
#define NFSMW_MD_DESPL_X NFSMW_MD_UNIR_(__imp__sub_8243, AF58)
#define NFSMW_MD_DESPL_Y NFSMW_MD_UNIR_(__imp__sub_8243, B020)
REX_EXTERN(NFSMW_MD_MUESTREO);
REX_EXTERN(NFSMW_MD_FIJA);
REX_EXTERN(NFSMW_MD_DESPL_X);
REX_EXTERN(NFSMW_MD_DESPL_Y);

namespace nfsmw::material_dibujo_nativo {
namespace {

// ---------------------------------------------------------------------------------------------------------------
// Guest memory: REX_RAW_ADDR from nfsmw_pch.h, without volatile.
// ---------------------------------------------------------------------------------------------------------------
[[gnu::always_inline]] inline uint32_t L8(uint8_t* base, uint32_t d) {
  return *REX_RAW_ADDR(d);
}
[[gnu::always_inline]] inline uint32_t L16(uint8_t* base, uint32_t d) {
  uint16_t v;
  std::memcpy(&v, REX_RAW_ADDR(d), 2);
  return __builtin_bswap16(v);
}
[[gnu::always_inline]] inline uint32_t L32(uint8_t* base, uint32_t d) {
  uint32_t v;
  std::memcpy(&v, REX_RAW_ADDR(d), 4);
  return __builtin_bswap32(v);
}
[[gnu::always_inline]] inline uint64_t L64(uint8_t* base, uint32_t d) {
  uint64_t v;
  std::memcpy(&v, REX_RAW_ADDR(d), 8);
  return __builtin_bswap64(v);
}
[[gnu::always_inline]] inline void E32(uint8_t* base, uint32_t d, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(REX_RAW_ADDR(d), &v, 4);
}
[[gnu::always_inline]] inline void E64(uint8_t* base, uint32_t d, uint64_t v) {
  v = __builtin_bswap64(v);
  std::memcpy(REX_RAW_ADDR(d), &v, 8);
}
// lfs: the word as a float, widened to double (as the generated code does: double(temp.f32)).
[[gnu::always_inline]] inline double Lfs(uint8_t* base, uint32_t d) {
  return double(std::bit_cast<float>(L32(base, d)));
}
// stfs: the double rounded to float (temp.f32 = float(x)).
[[gnu::always_inline]] inline void Stfs(uint8_t* base, uint32_t d, double x) {
  E32(base, d, std::bit_cast<uint32_t>(float(x)));
}
// Cache hint: it neither reads nor faults, even if the address is invalid.
[[gnu::always_inline]] inline void Anticipar(uint8_t* base, uint32_t d) {
  __builtin_prefetch(REX_RAW_ADDR(d));
}
// fctiwz as the generated code does it.
[[gnu::always_inline]] inline int64_t Fctiwz(double x) {
  return std::isnan(x) ? int64_t(0x80000000U)
                       : (x >= double(INT_MAX)) ? INT_MAX : simde_mm_cvttsd_si32(simde_mm_load_sd(&x));
}

// ---------------------------------------------------------------------------------------------------------------
// Fixed addresses (lis + offset, as 64-bit values where the original keeps them in a register) and the return
// address of each call (ctx.lr in the generated code).
// ---------------------------------------------------------------------------------------------------------------
constexpr uint32_t kMarco = 288;                    // stwu r1,-288(r1)
constexpr int64_t kLis82A3 = -2103246848;           // lis rX,-32093 (0x82A30000)
constexpr uint32_t kCacheEntradas = 0x82A2D174;     // the five entries of the previous call (-11916)
constexpr uint32_t kCacheEfecto = 0x82A2D188;       // the effect (-11896)
constexpr uint32_t kCacheBanderas = 0x82A2D18C;     // the flags (-11892)
constexpr uint32_t kDispositivo = 0x82A2CF60;       // the device (-12448)
constexpr uint32_t kFija = 0x82A2D160;              // the fixed texture of 8245_0F88 (-11936)
constexpr int64_t kLis828F = -2104557568;           // lis r11,-32113
constexpr uint32_t kByte452 = 0x828F3F72;           // lbz r29,16242(r11)
constexpr uint32_t kByteB9C = 0x828F4C26;           // lbz r9,19494(r11)
constexpr int64_t kLis8290 = -2104492032;           // lis rX,-32112
constexpr uint32_t kReferenciaAlfa = 0x828FCC48;    // -13240
constexpr int64_t kLis8291 = -2104426496;           // lis r10,-32111
constexpr uint32_t kAlfaActiva = 0x8290DB94;        // -9324
constexpr uint32_t kAlfaFuncion = 0x8290DB98;       // -9320
constexpr int64_t kLis8206 = -2113536000;           // lis r11,-32250
constexpr int64_t kLis820B = -2113208320;           // lis r11,-32245
constexpr int64_t kLis8294 = -2104229888;           // lis r10,-32108
constexpr uint32_t kMezcla = 0x8293CC10;            // lwz r26,-13296(r10)
constexpr int64_t kTablaSaltos = -2109407232 + 6924;  // lis r12,-32187; addi r12,r12,6924
constexpr int64_t kLis82A4 = -2103181312;           // lis r11,-32092
constexpr uint32_t kTiempo = 0x82A3967C;            // lwz r11,-27012(r11)
constexpr uint32_t kGlobalX = 0x82A2D154;           // -11948
constexpr uint32_t kGlobalY = 0x82A2D158;           // -11944
constexpr uint32_t kModoB9C = 0x82A2D164;           // -11932

enum Que : uint32_t {
  kF2E0 = 0, kF1F0, k9618, k9360, k0F88, k11E8, kAF58, kB020, k9988, kC00, kIndirecta, kQues
};

enum Camino : uint32_t {
  kCaminoCompleto = 1u << 0,   // past the cache: textures, states...
  kCaminoSegunda = 1u << 1,    // second texture with its two "integer as float" parameters
  kCaminoFija = 1u << 2,       // fifth texture = first entry: 8245_0F88
  kCaminoMaterial = 1u << 3,   // 8245_11E8
  kCaminoMezcla = 1u << 4,     // byte 86 != 0: blending (the switch)
  kCaminoB9C = 1u << 5,        // loc_82451B9C: the global byte with the mode
  kCaminoEnteros = 1u << 6,    // offset from two 16-bit integers (byte 82 == 3)
  kCaminoTiempo = 1u << 7,     // offset from the time with 8243_AF58 and 8243_B020
  kCaminoDivision = 1u << 8,   // offset from the time with a division
  kCaminoMatriz = 1u << 9,     // 8244_9C00
  kCaminos = 10,
};
constexpr const char* kNombresCamino[kCaminos] = {"completo", "segunda textura", "textura fija", "material",
                                                  "mezcla",   "modo B9C",        "enteros",      "tiempo",
                                                  "division", "matriz"};
constexpr uint32_t kCaminosRaros = kCaminoFija | kCaminoMaterial | kCaminoMezcla | kCaminoB9C | kCaminoEnteros |
                                   kCaminoTiempo | kCaminoDivision | kCaminoMatriz;

// ---------------------------------------------------------------------------------------------------------------
// The real calls: the same functions the original calls, through the same path.
// ---------------------------------------------------------------------------------------------------------------
struct Reales {
  [[gnu::always_inline]] static inline void Llamar(PPCContext& ctx, uint8_t* base, uint32_t que) {
    switch (que) {
      case kF2E0: sub_8244F2E0(ctx, base); break;
      case kF1F0: NFSMW_MD_MUESTREO(ctx, base); break;
      case k9618: sub_82449618(ctx, base); break;
      case k9360: sub_82449360(ctx, base); break;
      case k0F88: NFSMW_MD_FIJA(ctx, base); break;
      case k11E8: sub_824511E8(ctx, base); break;
      case kAF58: NFSMW_MD_DESPL_X(ctx, base); break;
      case kB020: NFSMW_MD_DESPL_Y(ctx, base); break;
      case k9988: sub_82449988(ctx, base); break;
      default: sub_82449C00(ctx, base); break;
    }
  }
  [[gnu::always_inline]] static inline void Indirecta(PPCContext& ctx, uint8_t* base, uint32_t destino) {
    REX_CALL_INDIRECT_FUNC(destino);
  }
};

// ---------------------------------------------------------------------------------------------------------------
// The whole of sub_82451558. L = Reales (for real) or Grabador (the guard, dry run). Returns the path (kCamino*).
// The volatile registers live in the context, as in the generated code (restrict: the compiler keeps them in
// host registers between calls); the non-volatile ones are local variables, as in the generated code.
// ---------------------------------------------------------------------------------------------------------------
template <class L>
uint32_t Nativa(PPCContext& __restrict ctx, uint8_t* base) {
  uint32_t camino = 0;
  uint64_t r23, r24, r25, r26, r27, r28, r29, r30, r31;
  double f29 = 0.0, f30 = 0.0, f31 = 0.0;
  uint32_t ctr;

  // --- Prologue: mflr r12; bl __savegprlr_23 (lr only); stfd f29-f31 (the zeroed locals); stwu r1,-288(r1) ---
  ctx.r12.u64 = ctx.lr;
  ctx.lr = 0x82451560;
  ctx.fpscr.disableFlushMode();
  E64(base, ctx.r1.u32 - 104, 0);
  E64(base, ctx.r1.u32 - 96, 0);
  E64(base, ctx.r1.u32 - 88, 0);
  {
    const uint32_t ea = ctx.r1.u32 - kMarco;
    E32(base, ea, ctx.r1.u32);
    ctx.r1.u32 = ea;
  }
  const uint32_t r1 = ctx.r1.u32;

  // --- 1. The cache ---
  ctx.r10.s64 = kLis82A3;
  r30 = ctx.r3.u64;
  r23 = ctx.r5.u64;
  r31 = ctx.r4.u64;
  ctx.r11.u64 = L32(base, kCacheEfecto);
  E32(base, kCacheEfecto, uint32_t(r30));
  ctx.r9.u64 = ctx.r11.u64 - r30;
  ctx.r8.u64 = L32(base, kCacheBanderas);
  E32(base, kCacheBanderas, uint32_t(r23));
  ctx.r8.u64 = ctx.r8.u64 - r23;
  uint32_t entrada[5];
  entrada[0] = L32(base, uint32_t(r31));
  ctx.r10.u64 = entrada[0];
  ctx.r9.u64 = ctx.r8.u64 | ctx.r9.u64;
  ctx.r8.u64 = L32(base, kCacheEntradas);
  E32(base, kCacheEntradas, ctx.r10.u32);
  ctx.r8.u64 = ctx.r8.u64 - ctx.r10.u64;
  for (uint32_t i = 1; i < 5; ++i) {
    entrada[i] = L32(base, uint32_t(r31) + 4 * i);
    ctx.r10.u64 = entrada[i];
    ctx.r9.u64 = ctx.r8.u64 | ctx.r9.u64;
    ctx.r8.u64 = L32(base, kCacheEntradas + 4 * i);
    ctx.r8.u64 = ctx.r8.u64 - ctx.r10.u64;
    E32(base, kCacheEntradas + 4 * i, ctx.r10.u32);
  }
  ctx.r11.u64 = ctx.r8.u64 | ctx.r9.u64;
  if (ctx.r11.s32 == 0) {
    goto salida;
  }
  // The five texture entries, requested now (hints: everything is read again in its place). The original reaches
  // the second to fifth ones only after the chain of the first one arrives.
  for (uint32_t i = 0; i < 5; ++i) {
    Anticipar(base, entrada[i]);
  }
  ctx.r11.u64 = L32(base, uint32_t(r31));
  ctx.r10.u64 = L32(base, ctx.r11.u32);
  r28 = L32(base, ctx.r10.u32 + 24);
  if (uint32_t(r28) == 0) {
    goto salida;
  }
  camino |= kCaminoCompleto;
  {
    // The effect description, which the rest reads field by field between the calls (only once the original has
    // read [this+12] too).
    const uint32_t descripcion = L32(base, uint32_t(r30) + 12);
    Anticipar(base, descripcion + 112);
    Anticipar(base, descripcion + 244);
    Anticipar(base, descripcion + 256);
    Anticipar(base, descripcion + 328);
    Anticipar(base, descripcion + 380);
    Anticipar(base, descripcion + 436);
    Anticipar(base, descripcion + 504);
    Anticipar(base, descripcion + 536);
  }

  // --- 2. The five textures ---
  ctx.r9.u64 = L32(base, uint32_t(r31) + 4);
  ctx.r5.u64 = r28;
  ctx.r7.u64 = L32(base, uint32_t(r31) + 12);
  ctx.r4.s64 = ctx.r1.s64 + 80;
  ctx.r8.u64 = L32(base, uint32_t(r31) + 8);
  ctx.r6.u64 = L32(base, uint32_t(r31) + 16);
  ctx.r11.u64 = L32(base, ctx.r9.u32);
  ctx.r9.u64 = L32(base, ctx.r7.u32);
  ctx.r7.u64 = L32(base, uint32_t(r30) + 12);
  ctx.r10.u64 = L32(base, ctx.r8.u32);
  ctx.r8.u64 = L32(base, ctx.r6.u32);
  r29 = L32(base, ctx.r11.u32 + 24);
  r25 = L32(base, ctx.r9.u32 + 24);
  ctx.r6.u64 = L32(base, ctx.r7.u32 + 112);
  r26 = L32(base, ctx.r10.u32 + 24);
  r24 = L32(base, ctx.r8.u32 + 24);
  E32(base, r1 + 80, ctx.r6.u32);
  ctx.lr = 0x82451670;
  L::Llamar(ctx, base, kF2E0);
  ctx.r11.s64 = 0;
  ctx.r5.u64 = L32(base, uint32_t(r31));
  ctx.r4.s64 = ctx.r1.s64 + 80;
  ctx.r3.u64 = r30;
  E32(base, ctx.r1.u32 + 80, ctx.r11.u32);
  ctx.lr = 0x82451688;
  L::Llamar(ctx, base, kF1F0);
  r27 = uint64_t(kLis82A3);
  ctx.r5.s64 = 1;
  ctx.r4.s64 = 0;
  ctx.r3.u64 = L32(base, kDispositivo);
  ctx.r10.u64 = L32(base, ctx.r3.u32 + 512);
  ctx.lr = 0x824516A4;
  L::Indirecta(ctx, base, ctx.r10.u32);
  if (uint32_t(r29) != 0) {
    ctx.r9.u64 = L32(base, uint32_t(r30) + 12);
    ctx.r11.u64 = L32(base, ctx.r9.u32 + 380);
    if (ctx.r11.u32 != 0) {
      camino |= kCaminoSegunda;
      ctx.r5.u64 = r29;
      E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
      ctx.r4.s64 = ctx.r1.s64 + 96;
      ctx.r3.u64 = r30;
      ctx.lr = 0x824516D0;
      L::Llamar(ctx, base, kF2E0);
      ctx.r4.s64 = ctx.r1.s64 + 80;
      ctx.r3.u64 = r30;
      ctx.r5.u64 = L32(base, uint32_t(r31) + 4);
      ctx.lr = 0x824516E0;
      L::Llamar(ctx, base, kF1F0);
      ctx.r8.u64 = L32(base, uint32_t(r30) + 12);
      ctx.r4.u64 = L32(base, ctx.r8.u32 + 264);
      if (ctx.r4.u32 != 0) {
        ctx.r7.u64 = L32(base, uint32_t(r31) + 4);
        ctx.r11.s64 = 1;
        ctx.r6.u64 = L8(base, ctx.r7.u32 + 85);
        if (ctx.r6.u32 == 0) {
          ctx.r11.s64 = 0;
        }
        ctx.r5.s64 = ctx.r1.s64 + 96;
        ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
        E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
        ctx.lr = 0x82451718;
        L::Llamar(ctx, base, k9618);
      }
      ctx.r5.u64 = L32(base, uint32_t(r30) + 12);  // loc_82451718
      ctx.r4.u64 = L32(base, ctx.r5.u32 + 256);
      if (ctx.r4.u32 != 0) {
        ctx.r11.s64 = 1;
        if (uint32_t(r28) == uint32_t(r29)) {
          ctx.r11.s64 = 0;
        }
        ctx.r5.s64 = ctx.r1.s64 + 96;
        ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
        E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
        ctx.lr = 0x82451748;
        L::Llamar(ctx, base, k9618);
      }
    }
  }
  if (uint32_t(r26) != 0) {  // loc_82451748
    ctx.r4.u64 = L32(base, uint32_t(r30) + 12);
    ctx.r11.u64 = L32(base, ctx.r4.u32 + 244);
    if (ctx.r11.u32 != 0) {
      ctx.r5.u64 = r26;
      E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
      ctx.r4.s64 = ctx.r1.s64 + 96;
      ctx.r3.u64 = r30;
      ctx.lr = 0x82451774;
      L::Llamar(ctx, base, kF2E0);
      ctx.r4.s64 = ctx.r1.s64 + 80;
      ctx.r3.u64 = r30;
      ctx.r5.u64 = L32(base, uint32_t(r31) + 8);
      ctx.lr = 0x82451784;
      L::Llamar(ctx, base, kF1F0);
    }
  }
  if (uint32_t(r25) != 0) {  // loc_82451784
    ctx.r3.u64 = L32(base, uint32_t(r30) + 12);
    ctx.r11.u64 = L32(base, ctx.r3.u32 + 504);
    if (ctx.r11.u32 != 0) {
      ctx.r5.u64 = r25;
      E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
      ctx.r4.s64 = ctx.r1.s64 + 96;
      ctx.r3.u64 = r30;
      ctx.lr = 0x824517B0;
      L::Llamar(ctx, base, kF2E0);
      ctx.r4.s64 = ctx.r1.s64 + 80;
      ctx.r3.u64 = r30;
      ctx.r5.u64 = L32(base, uint32_t(r31) + 12);
      ctx.lr = 0x824517C0;
      L::Llamar(ctx, base, kF1F0);
    }
  }
  if (uint32_t(r24) != 0) {  // loc_824517C0
    ctx.r11.u64 = L32(base, uint32_t(r30) + 12);
    ctx.r10.u64 = L32(base, ctx.r11.u32 + 384);
    if (ctx.r10.u32 != 0) {
      ctx.r9.u64 = L32(base, uint32_t(r31));
      ctx.r8.u64 = L32(base, uint32_t(r31) + 16);
      if (ctx.r9.u32 == ctx.r8.u32) {
        camino |= kCaminoFija;
        ctx.lr = 0x824517EC;
        L::Llamar(ctx, base, k0F88);
        ctx.r7.u64 = L32(base, ctx.r3.u32);
        r24 = L32(base, ctx.r7.u32 + 24);
      }
      ctx.r6.u64 = L32(base, uint32_t(r30) + 12);  // loc_824517F4
      ctx.r5.u64 = r24;
      ctx.r4.s64 = ctx.r1.s64 + 96;
      ctx.r3.u64 = r30;
      ctx.r11.u64 = L32(base, ctx.r6.u32 + 384);
      E32(base, ctx.r1.u32 + 96, ctx.r11.u32);
      ctx.lr = 0x82451810;
      L::Llamar(ctx, base, kF2E0);
      ctx.r4.s64 = ctx.r1.s64 + 80;
      ctx.r5.u64 = L32(base, uint32_t(r31) + 16);
      ctx.r3.u64 = r30;
      ctx.lr = 0x82451820;
      L::Llamar(ctx, base, kF1F0);
    }
  }

  // --- 3. loc_82451820: parameter +452 and the material parameters ---
  ctx.r10.u64 = L32(base, uint32_t(r30) + 12);
  ctx.r4.u64 = L32(base, ctx.r10.u32 + 452);
  if (ctx.r4.u32 != 0) {
    ctx.r11.s64 = kLis828F;
    ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
    ctx.r5.s64 = ctx.r1.s64 + 96;
    r29 = L8(base, kByte452);
    E32(base, ctx.r1.u32 + 96, uint32_t(r29));
    ctx.lr = 0x82451848;
    L::Llamar(ctx, base, k9618);
    if (uint32_t(r29) != 0) {
      camino |= kCaminoMaterial;
      ctx.r3.u64 = r30;
      ctx.lr = 0x82451858;
      L::Llamar(ctx, base, k11E8);
    }
  }

  // --- 4. loc_82451858: two float parameters ---
  ctx.r9.u64 = L32(base, uint32_t(r30) + 12);
  ctx.r11.s64 = kLis8206;
  r25 = uint64_t(ctx.r11.s64 + 7400);
  ctx.r4.u64 = L32(base, ctx.r9.u32 + 436);
  ctx.fpscr.disableFlushMode();
  f31 = Lfs(base, uint32_t(r25));
  if (ctx.r4.u32 != 0) {
    ctx.r8.u64 = L16(base, uint32_t(r30) + 4);
    if (ctx.r8.u32 == 15) {
      ctx.f0.f64 = f31;
    } else {
      ctx.f0.f64 = Lfs(base, uint32_t(r25) + 4944);
    }
    ctx.r5.s64 = ctx.r1.s64 + 96;
    ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
    Stfs(base, ctx.r1.u32 + 96, ctx.f0.f64);
    ctx.lr = 0x8245189C;
    L::Llamar(ctx, base, k9360);
  }
  ctx.r7.u64 = L32(base, uint32_t(r30) + 12);  // loc_8245189C
  ctx.r4.u64 = L32(base, ctx.r7.u32 + 328);
  if (ctx.r4.u32 != 0) {
    ctx.r5.s64 = ctx.r1.s64 + 96;
    ctx.fpscr.disableFlushMode();
    ctx.f0.f64 = Lfs(base, uint32_t(r25) - 3792);
    ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
    Stfs(base, ctx.r1.u32 + 96, ctx.f0.f64);
    ctx.lr = 0x824518C0;
    L::Llamar(ctx, base, k9360);
  }

  // --- 5. loc_824518C0: render states ---
  ctx.r6.u64 = L32(base, uint32_t(r31));
  ctx.r5.u64 = L8(base, ctx.r6.u32 + 87);
  {
    const bool alfa_fija = (ctx.r5.u32 & 0x4) != 0;
    ctx.r3.u64 = ctx.r5.u32 & 0x4;
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    if (alfa_fija) {
      ctx.r10.s64 = kLis8290;
      ctx.r9.u64 = L32(base, ctx.r3.u32 + 308);
      ctx.r11.s64 = 15;
      ctx.r4.s64 = 15;
      E32(base, kReferenciaAlfa, ctx.r11.u32);
      ctr = ctx.r9.u32;
    } else {
      ctx.r11.s64 = kLis8290;
      ctx.r8.u64 = L32(base, ctx.r3.u32 + 308);
      ctx.r4.u64 = L32(base, kReferenciaAlfa);
      ctr = ctx.r8.u32;
    }
  }
  ctx.lr = 0x82451908;  // loc_82451904
  L::Indirecta(ctx, base, ctr);
  ctx.r7.u64 = L32(base, uint32_t(r31));
  ctx.r6.u64 = L8(base, ctx.r7.u32 + 85);
  if (ctx.r6.u32 == 1) {
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    r29 = 1;
    ctx.r4.s64 = 1;
    ctx.r5.u64 = L32(base, ctx.r3.u32 + 192);
    ctx.lr = 0x82451930;
    L::Indirecta(ctx, base, ctx.r5.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r10.s64 = kLis8291;
    ctx.r11.s64 = 1;
    ctx.r4.s64 = 50;
    ctx.r9.u64 = L32(base, ctx.r3.u32 + 196);
    E32(base, kAlfaActiva, ctx.r11.u32);
    ctx.lr = 0x82451950;
    L::Indirecta(ctx, base, ctx.r9.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r10.s64 = kLis8291;
    ctx.r11.s64 = 50;
    ctx.r4.s64 = 4;
    ctx.r8.u64 = L32(base, ctx.r3.u32 + 200);
    E32(base, kAlfaFuncion, ctx.r11.u32);
    ctr = ctx.r8.u32;
  } else {  // loc_82451970
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    r29 = 0;
    ctx.r4.s64 = 0;
    ctx.r7.u64 = L32(base, ctx.r3.u32 + 192);
    ctx.lr = 0x82451988;
    L::Indirecta(ctx, base, ctx.r7.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r10.s64 = kLis8291;
    ctx.r11.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r6.u64 = L32(base, ctx.r3.u32 + 196);
    E32(base, kAlfaActiva, ctx.r11.u32);
    ctx.lr = 0x824519A8;
    L::Indirecta(ctx, base, ctx.r6.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r10.s64 = kLis8291;
    ctx.r11.s64 = 0;
    ctx.r4.s64 = 4;
    ctx.r5.u64 = L32(base, ctx.r3.u32 + 200);
    E32(base, kAlfaFuncion, ctx.r11.u32);
    ctr = ctx.r5.u32;
  }
  ctx.lr = 0x824519C8;  // loc_824519C4
  L::Indirecta(ctx, base, ctr);
  ctx.r4.u64 = L32(base, uint32_t(r31));
  ctx.r3.u64 = L8(base, ctx.r4.u32 + 86);
  ctx.r11.s64 = ctx.r3.s8;
  if (ctx.r11.s32 == 0) {
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    r26 = 1;
    ctx.r4.s64 = 0;
    ctx.r11.u64 = L32(base, ctx.r3.u32 + 156);
    ctx.lr = 0x824519F4;
    L::Indirecta(ctx, base, ctx.r11.u32);
    if (r29 == 0) {  // cmpwi cr6,r29,0 (r29 is 0 or 1 here)
      ctx.r10.u64 = L32(base, uint32_t(r31));
      ctx.r11.s64 = 1;
      ctx.r9.u64 = L8(base, ctx.r10.u32 + 87);
      ctx.r7.u64 = ctx.r9.u32 & 0x2;
      if (ctx.r7.s32 == 0) {
        ctx.r11.s64 = 0;
      }
      ctx.r6.u64 = ctx.r11.u32 & 0xFF;  // loc_82451A18
      if (ctx.r6.u32 == 0) {
        // loc_82451B9C
        ctx.r11.s64 = kLis828F;
        ctx.r9.u64 = L8(base, kByteB9C);
        if (ctx.r9.u32 != 0) {
          camino |= kCaminoB9C;
          ctx.r11.s64 = kLis82A3;
          ctx.r10.s64 = 1;
          ctx.r11.u64 = L32(base, kModoB9C);
          if (ctx.r11.u32 != 2) {
            ctx.r10.s64 = 0;
          }
          ctx.r8.u64 = uint32_t(r23) & 0x40000;  // loc_82451BC4
          ctx.r11.s64 = 1;
          if (ctx.r8.u32 == 0) {
            ctx.r11.s64 = 0;
          }
          ctx.r7.u64 = ctx.r11.u64 ^ ctx.r10.u64;  // loc_82451BD8
          ctx.r4.s64 = ctx.r7.s32 != 0 ? 2 : 6;
          goto estados_finales;  // loc_82451A28
        }
      }
    }
  } else {
    // loc_82451AD8: blending, with the factors from the switch over byte 86
    camino |= kCaminoMezcla;
    ctx.r10.s64 = kLis8294;
    ctx.r11.s64 = ctx.r11.s64 + -1;
    r29 = 6;
    r28 = 7;
    r26 = L32(base, kMezcla);
    if (ctx.r11.u32 <= 5) {
      ctx.r12.s64 = kTablaSaltos;
      ctx.r0.u64 = __builtin_rotateleft64(ctx.r11.u32 | (ctx.r11.u64 << 32), 2) & 0xFFFFFFFC;
      ctx.r0.u64 = L32(base, ctx.r12.u32 + ctx.r0.u32);
      switch (ctx.r11.u32) {
        case 0: r29 = 6; r28 = 7; break;
        case 1: r29 = 6; r28 = 1; break;
        case 2: r29 = 0; r28 = 5; break;
        case 3: break;
        case 4: r29 = 10; r28 = 11; break;
        default: r29 = 10; r28 = 1; break;  // 5
      }
    }
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);  // loc_82451B5C
    ctx.r4.s64 = 1;
    ctx.r5.u64 = L32(base, ctx.r3.u32 + 156);
    ctx.lr = 0x82451B70;
    L::Indirecta(ctx, base, ctx.r5.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r4.u64 = r29;
    ctx.r11.u64 = L32(base, ctx.r3.u32 + 168);
    ctx.lr = 0x82451B84;
    L::Indirecta(ctx, base, ctx.r11.u32);
    ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
    ctx.r4.u64 = r28;
    ctx.r10.u64 = L32(base, ctx.r3.u32 + 172);
    ctx.lr = 0x82451B98;
    L::Indirecta(ctx, base, ctx.r10.u32);
  }
  ctx.r4.s64 = 0;  // loc_82451A24
estados_finales:   // loc_82451A28
  ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
  ctx.r6.u64 = L32(base, ctx.r3.u32 + 152);
  ctx.lr = 0x82451A38;
  L::Indirecta(ctx, base, ctx.r6.u32);
  ctx.r3.u64 = L32(base, uint32_t(r27) - 12448);
  ctx.r4.u64 = r26;
  ctx.r5.u64 = L32(base, ctx.r3.u32 + 144);
  ctx.lr = 0x82451A4C;
  L::Indirecta(ctx, base, ctx.r5.u32);

  // --- 6. The texture offset ---
  ctx.r4.u64 = L32(base, uint32_t(r30) + 12);
  r29 = L32(base, ctx.r4.u32 + 536);
  if (uint32_t(r29) == 0) {
    goto salida;
  }
  {
  ctx.r11.u64 = L16(base, uint32_t(r30) + 4);
  ctx.r3.s64 = ctx.r11.s64 + -17;
  ctx.r10.s64 = ctx.r11.s64 + -3;
  ctx.r9.u64 = ~(ctx.r10.u64 & ctx.r3.u64);
  ctx.r8.u64 = ctx.r9.u64 | ~ctx.r11.u64;
  bool sin_desplazamiento = ctx.r8.s32 == 0;
  if (!sin_desplazamiento) {
    r31 = L32(base, uint32_t(r31));
    ctx.r7.u64 = L8(base, uint32_t(r31) + 82);
    ctx.r11.s64 = ctx.r7.s8;
    sin_desplazamiento = ctx.r11.s32 == 0;
  }
  if (sin_desplazamiento) {  // loc_82451CF8
    ctx.fpscr.disableFlushMode();
    f30 = f31;
    f29 = f31;
  } else if (ctx.r11.s32 == 3) {
    camino |= kCaminoEnteros;
    ctx.r6.u64 = L16(base, uint32_t(r31) + 94);
    ctx.r5.u64 = L16(base, uint32_t(r31) + 96);
    ctx.r11.s64 = ctx.r6.s16;
    ctx.r10.s64 = ctx.r5.s16;
    E64(base, ctx.r1.u32 + 96, ctx.r11.u64);
    ctx.fpscr.disableFlushMode();
    ctx.f0.u64 = L64(base, ctx.r1.u32 + 96);
    E64(base, ctx.r1.u32 + 80, ctx.r10.u64);
    ctx.f13.u64 = L64(base, ctx.r1.u32 + 80);
    ctx.f12.f64 = double(ctx.f0.s64);
    ctx.r11.s64 = kLis820B;
    ctx.f11.f64 = double(ctx.f13.s64);
    ctx.f0.f64 = Lfs(base, ctx.r11.u32 + 1696);
    ctx.f10.f64 = double(float(ctx.f12.f64));
    ctx.f9.f64 = double(float(ctx.f11.f64));
    f29 = double(float(ctx.f10.f64 * ctx.f0.f64));
    f30 = double(float(ctx.f9.f64 * ctx.f0.f64));
  } else {
    // loc_82451BF4: from the game time
    ctx.r11.s64 = kLis82A4;
    ctx.r11.u64 = L32(base, kTiempo);
    ctx.r9.s64 = ctx.r11.s32;
    ctx.r11.s64 = kLis82A3;
    E64(base, ctx.r1.u32 + 96, ctx.r9.u64);
    ctx.fpscr.disableFlushMode();
    ctx.f8.u64 = L64(base, ctx.r1.u32 + 96);
    ctx.f7.f64 = double(ctx.f8.s64);
    ctx.f0.f64 = Lfs(base, kGlobalX);
    ctx.r11.s64 = kLis820B;
    const bool x_cero = ctx.f0.f64 == f31;  // fcmpu cr6,f0,f31 (only eq is used)
    ctx.f13.f64 = Lfs(base, ctx.r11.u32 + 76);
    ctx.r11.s64 = kLis82A3;
    ctx.f6.f64 = double(float(ctx.f7.f64));
    f30 = double(float(ctx.f6.f64 * ctx.f13.f64));
    ctx.f13.f64 = Lfs(base, kGlobalY);
    if (x_cero && ctx.f13.f64 == f31) {
      camino |= kCaminoTiempo;
      ctx.r3.u64 = r31;
      ctx.f1.f64 = f30;
      ctx.lr = 0x82451C48;
      L::Llamar(ctx, base, kAF58);
      ctx.r3.u64 = r31;
      ctx.fpscr.disableFlushMode();
      f29 = ctx.f1.f64;
      Stfs(base, ctx.r1.u32 + 80, f29);
      ctx.f1.f64 = f30;
      ctx.lr = 0x82451C5C;
      L::Llamar(ctx, base, kB020);
      ctx.fpscr.disableFlushMode();
      f30 = ctx.f1.f64;
      goto vector;  // loc_82451D04
    }
    // loc_82451C64
    camino |= kCaminoDivision;
    ctx.r8.u64 = L16(base, uint32_t(r31) + 68);
    ctx.r7.s64 = ctx.r1.s64 + 80;
    ctx.r6.u64 = L16(base, uint32_t(r31) + 70);
    ctx.r3.s64 = ctx.r8.s16;
    ctx.r11.s64 = ctx.r6.s16;
    E64(base, ctx.r1.u32 + 96, ctx.r3.u64);
    ctx.fpscr.disableFlushMode();
    ctx.f5.u64 = L64(base, ctx.r1.u32 + 96);
    ctx.f4.f64 = double(ctx.f5.s64);
    E64(base, ctx.r1.u32 + 80, ctx.r11.u64);
    ctx.f3.u64 = L64(base, ctx.r1.u32 + 80);
    ctx.f2.f64 = double(ctx.f3.s64);
    ctx.f1.f64 = double(float(ctx.f4.f64));
    ctx.f12.f64 = double(float(ctx.f2.f64));
    ctx.f11.f64 = double(float(ctx.f0.f64 / ctx.f1.f64));
    ctx.f10.f64 = double(float(ctx.f13.f64 / ctx.f12.f64));
    ctx.f0.f64 = double(float(ctx.f11.f64 * f30));
    ctx.f13.f64 = double(float(ctx.f10.f64 * f30));
    ctx.f9.s64 = Fctiwz(ctx.f0.f64);
    E32(base, ctx.r7.u32, ctx.f9.u32);
    ctx.r10.u64 = L32(base, ctx.r1.u32 + 80);
    ctx.r9.s64 = ctx.r1.s64 + 80;
    ctx.f8.s64 = Fctiwz(ctx.f13.f64);
    ctx.r8.s64 = ctx.r10.s32;
    E32(base, ctx.r9.u32, ctx.f8.u32);
    ctx.r7.u64 = L32(base, ctx.r1.u32 + 80);
    ctx.r6.s64 = ctx.r7.s32;
    E64(base, ctx.r1.u32 + 96, ctx.r8.u64);
    ctx.f7.u64 = L64(base, ctx.r1.u32 + 96);
    ctx.f6.f64 = double(ctx.f7.s64);
    E64(base, ctx.r1.u32 + 96, ctx.r6.u64);
    ctx.f4.u64 = L64(base, ctx.r1.u32 + 96);
    ctx.f3.f64 = double(ctx.f4.s64);
    ctx.f5.f64 = double(float(ctx.f6.f64));
    ctx.f2.f64 = double(float(ctx.f3.f64));
    f29 = double(float(ctx.f0.f64 - ctx.f5.f64));
    f30 = double(float(ctx.f13.f64 - ctx.f2.f64));
  }
  ctx.fpscr.disableFlushMode();  // loc_82451D00
  Stfs(base, ctx.r1.u32 + 80, f29);
  }
vector:  // loc_82451D04
  ctx.r5.s64 = ctx.r1.s64 + 80;
  ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
  ctx.r4.u64 = r29;
  ctx.fpscr.disableFlushMode();
  Stfs(base, ctx.r1.u32 + 84, f30);
  Stfs(base, ctx.r1.u32 + 88, f31);
  Stfs(base, ctx.r1.u32 + 92, f31);
  ctx.lr = 0x82451D20;
  L::Llamar(ctx, base, k9988);
  ctx.r5.u64 = L32(base, uint32_t(r30) + 12);
  ctx.r4.u64 = L32(base, ctx.r5.u32 + 540);
  if (ctx.r4.u32 != 0) {
    camino |= kCaminoMatriz;
    ctx.r5.s64 = ctx.r1.s64 + 112;
    ctx.fpscr.disableFlushMode();
    ctx.f0.f64 = Lfs(base, uint32_t(r25) + 4944);
    ctx.r3.u64 = L32(base, uint32_t(r30) + 28);
    const uint32_t m = ctx.r1.u32;
    Stfs(base, m + 112, ctx.f0.f64);
    Stfs(base, m + 116, f31);
    Stfs(base, m + 120, f31);
    Stfs(base, m + 124, f31);
    Stfs(base, m + 128, f31);
    Stfs(base, m + 132, ctx.f0.f64);
    Stfs(base, m + 136, f31);
    Stfs(base, m + 140, f31);
    Stfs(base, m + 152, ctx.f0.f64);
    Stfs(base, m + 156, f31);
    Stfs(base, m + 160, f31);
    Stfs(base, m + 164, f31);
    Stfs(base, m + 168, f31);
    Stfs(base, m + 172, ctx.f0.f64);
    Stfs(base, m + 144, f29);
    Stfs(base, m + 148, f30);
    ctx.lr = 0x82451D80;
    L::Llamar(ctx, base, kC00);
  }

salida:  // loc_82451D80: addi r1,r1,288; lfd f29-f31 (nobody reads them); b __restgprlr_23 (it just returns)
  ctx.r1.s64 = ctx.r1.s64 + kMarco;
  ctx.fpscr.disableFlushMode();
  return camino;
}

// ---------------------------------------------------------------------------------------------------------------
// Guard: call recorder, memory areas and the literal copy of the original.
// ---------------------------------------------------------------------------------------------------------------
constexpr uint32_t kMaxLlamadas = 32;  // 27 at most
constexpr uint32_t kMaxZonas = 6;
constexpr uint32_t kMaxBytesZonas = 512;

static_assert(offsetof(PPCContext, r13) == offsetof(PPCContext, r3) + 13 * sizeof(PPCRegister),
              "r3, r0, r1, r2, r4..r13 seguidos");
static_assert(offsetof(PPCContext, f13) == offsetof(PPCContext, f0) + 13 * sizeof(PPCRegister), "f0..f13 seguidos");
static_assert(offsetof(PPCContext, v13) == offsetof(PPCContext, v0) + 13 * sizeof(PPCVRegister), "v0..v13 seguidos");

// What a call (or the exit) sees: all the volatiles, the FPCR, the last indirect call and the written memory.
struct Foto {
  uint32_t que;
  uint32_t destino;
  uint64_t memoria;
  uint64_t r[14];      // r3, r0, r1, r2, r4 ... r13 (the PPCContext order)
  uint64_t lr;
  uint64_t f[14];      // f0 ... f13
  uint8_t v[14 * 16];  // v0 ... v13
  uint32_t csr;
  uint32_t ultimo_indirecto;
};
constexpr const char* kNombresR[14] = {"r3", "r0", "r1", "r2", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12",
                                       "r13"};

void Fotografiar(const PPCContext& c, Foto& f) {
  std::memcpy(f.r, &c.r3, sizeof(f.r));
  f.lr = c.lr;
  std::memcpy(f.f, &c.f0, sizeof(f.f));
  std::memcpy(f.v, &c.v0, sizeof(f.v));
  f.csr = c.fpscr.csr;
  f.ultimo_indirecto = c.last_indirect_target;
}

// As a called function would: the volatiles change (with a value that depends on the call).
void Ensuciar(PPCContext& c, uint32_t k) {
  const uint64_t marca = 0xC0DE000000000000ull | (uint64_t(k) << 24);
  PPCRegister* const r = &c.r3;
  for (uint32_t i = 0; i < 14; ++i) {
    if (i != 2 && i != 3 && i != 13) {  // r1, r2 and r13 are not touched by anyone
      r[i].u64 = marca | (0x10u + i);
    }
  }
  c.lr = marca | 0xFF;
  PPCRegister* const f = &c.f0;
  for (uint32_t i = 0; i < 14; ++i) {
    f[i].u64 = marca | (0x100u + i);
  }
  uint8_t* const v = c.v0.u8;
  for (uint32_t i = 0; i < 14 * 16; ++i) {
    v[i] = uint8_t(0xA5u ^ (k * 29u) ^ i);
  }
  c.last_indirect_target = 0xC0DE0000u | k;
}

struct Zonas {
  uint32_t n = 0;
  uint32_t total = 0;
  uint32_t direccion[kMaxZonas];
  uint32_t bytes[kMaxZonas];
  bool Agregar(uint32_t d, uint32_t b) {
    if (n == kMaxZonas || total + b > kMaxBytesZonas || uint64_t(d) + b > 0xE0000000ull) {
      return false;
    }
    direccion[n] = d;
    bytes[n] = b;
    ++n;
    total += b;
    return true;
  }
  void Copiar(uint8_t* base, uint8_t* destino) const {
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; ++i) {
      std::memcpy(destino + o, REX_RAW_ADDR(direccion[i]), bytes[i]);
      o += bytes[i];
    }
  }
  void Restaurar(uint8_t* base, const uint8_t* origen) const {
    uint32_t o = total;
    for (uint32_t i = n; i-- > 0;) {
      o -= bytes[i];
      std::memcpy(REX_RAW_ADDR(direccion[i]), origen + o, bytes[i]);
    }
  }
  uint64_t Suma(uint8_t* base) const {
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < n; ++i) {
      const uint8_t* p = REX_RAW_ADDR(direccion[i]);
      uint32_t k = 0;
      for (; k + 8 <= bytes[i]; k += 8) {
        uint64_t w;
        std::memcpy(&w, p + k, 8);
        h = (h ^ w) * 0x100000001B3ull;
        h ^= h >> 29;
      }
      for (; k < bytes[i]; ++k) {
        h = (h ^ p[k]) * 0x100000001B3ull;
      }
      h = (h ^ direccion[i]) * 0x100000001B3ull;
    }
    return h;
  }
};

[[gnu::always_inline]] inline bool Solapa(uint32_t a, uint32_t n, uint32_t b, uint32_t m) {
  return uint64_t(a) < uint64_t(b) + m && uint64_t(b) < uint64_t(a) + n;
}

// The areas the copy and the native version write in a dry run: the frame (with the three stfd of the prologue),
// the cache and the three globals of the render states. Everything else the function writes is through the
// calls (which do not run in the dry run). If the entry array overlaps them, the call is not checked.
bool CalcularZonas(const PPCContext& ctx, Zonas& z) {
  const uint32_t pila = ctx.r1.u32;
  const uint32_t entradas = ctx.r4.u32;
  if (pila < 0x10000u + kMarco || entradas < 0x10000u) {
    return false;
  }
  const uint32_t marco = pila - kMarco;
  if (Solapa(entradas, 20, marco, kMarco) || Solapa(entradas, 20, kCacheEntradas, 28) ||
      Solapa(entradas, 20, kReferenciaAlfa, 4) || Solapa(entradas, 20, kAlfaActiva, 8)) {
    return false;
  }
  return z.Agregar(marco, kMarco) && z.Agregar(kCacheEntradas, 28) && z.Agregar(kReferenciaAlfa, 4) &&
         z.Agregar(kAlfaActiva, 8);
}

struct Grabacion {
  uint32_t n;
  bool sin_fija;  // 8245_0F88 had nothing kept yet: the call is not compared
  Foto llamadas[kMaxLlamadas];
  Foto salida;
};
// Guard state. One thread uses it at a time (g_comprobando).
std::atomic<bool> g_comprobando{false};
Grabacion* t_grabacion = nullptr;
const Zonas* t_zonas = nullptr;
uint8_t* t_base = nullptr;
Grabacion g_copia;
Grabacion g_nativa;
uint8_t g_antes[kMaxBytesZonas];
uint8_t g_mem_copia[kMaxBytesZonas];
uint8_t g_mem_nativa[kMaxBytesZonas];

[[gnu::noinline]] void Grabar(PPCContext& ctx, uint32_t que, uint32_t destino) {
  Grabacion& g = *t_grabacion;
  const uint32_t k = g.n++;
  if (k < kMaxLlamadas) {
    Foto& f = g.llamadas[k];
    Fotografiar(ctx, f);
    f.que = que;
    f.destino = destino;
    f.memoria = t_zonas->Suma(t_base);
  }
  Ensuciar(ctx, k);
  if (que == k0F88) {
    // Its r3 is read afterwards: the pointer it keeps (what it returns when it already has one).
    uint8_t* const base = t_base;
    const uint32_t fija = L32(base, kFija);
    if (fija == 0) {
      g.sin_fija = true;
      ctx.r3.u64 = kDispositivo;  // something readable, so that the dry run goes on; it is not compared
    } else {
      ctx.r3.u64 = fija;
    }
  }
}

// Dry run: nothing is called; what the call would see is recorded and the volatiles are dirtied.
struct Grabador {
  static void Llamar(PPCContext& ctx, uint8_t* base, uint32_t que) { Grabar(ctx, que, 0); }
  static void Indirecta(PPCContext& ctx, uint8_t* base, uint32_t destino) { Grabar(ctx, kIndirecta, destino); }
};

// ==== LITERAL COPY of sub_82451558 (tools/copia_literal.py): the generated code without comments; the calls go
// ==== through the policy. Do not edit by hand: the tool rebuilds it from the current generated code.
#define NFSMW_MD_LLAMAR(c, b, que) Llamadas::Llamar(c, b, que)
#define NFSMW_MD_INDIRECTA(c, b, destino) Llamadas::Indirecta(c, b, destino)
#include "copias_literales/CopiaMaterialDibujo.inc"
#undef NFSMW_MD_LLAMAR
#undef NFSMW_MD_INDIRECTA
// ==== END OF THE LITERAL COPY

// ---------------------------------------------------------------------------------------------------------------
// Counters, report, guard and call.
// ---------------------------------------------------------------------------------------------------------------
constexpr uint64_t kComprobaciones = 20000;
constexpr uint64_t kMinimoRaro = 2000;
constexpr uint64_t kVentanaRaros = 500000;  // ~8 s in a race: Predecir reads several lines per call (measured: 0.6 %
                                            // of the Main XThread while it is open), and some paths never occur
constexpr uint64_t kPeriodo = 4096;
constexpr uint64_t kMedidaOriginal = 512;

enum Motivo : uint32_t { kPorApagada = 0, kPorComprobacion = 1, kPorMedida = 2, kMotivos = 3 };

std::atomic<uint64_t> g_llamadas{0};
std::atomic<uint64_t> g_por_combinacion[1u << kCaminos];  // native calls in the period, per combination of paths
std::atomic<uint64_t> g_originales[kMotivos];
std::atomic<uint64_t> g_ns_nativa{0}, g_muestras_nativa{0};
std::atomic<uint64_t> g_ns_original{0}, g_muestras_original{0};
std::atomic<uint64_t> g_comprobadas{0};
std::atomic<uint64_t> g_comprobadas_camino[kCaminos];
std::atomic<uint64_t> g_saltadas{0};
std::atomic<uint32_t> g_raros_listos{0};
std::atomic<bool> g_raros_abiertos{true};
std::atomic<bool> g_apagado{false};
std::atomic<int64_t> g_siguiente_ms{0};
std::atomic<int8_t> g_activo{-1};

template <typename T>
inline void Sumar(std::atomic<T>& c, T n) {
  c.store(c.load(std::memory_order_relaxed) + n, std::memory_order_relaxed);
}

inline int64_t AhoraNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline bool Activo() {
  int8_t a = g_activo.load(std::memory_order_relaxed);
  if (a < 0) [[unlikely]] {
    a = REXCVAR_GET(nfsmw_material_dibujo_nativo) ? 1 : 0;
    g_activo.store(a, std::memory_order_relaxed);
  }
  return a != 0;
}

inline void AnotarCamino(uint32_t c) {
  Sumar(g_por_combinacion[c], uint64_t(1));
}

void Informe() {
  const int64_t ahora = AhoraNs() / 1000000;
  const int64_t siguiente = g_siguiente_ms.load(std::memory_order_relaxed);
  if (ahora < siguiente) {
    return;
  }
  g_siguiente_ms.store(ahora + 10000, std::memory_order_relaxed);
  if (siguiente == 0) {
    REXLOG_INFO("[material_dibujo] material de cada dibujo (sub_82451558) {}",
                Activo() ? "en nativo: empieza comprobando contra la copia literal de la original"
                         : "por la original (nfsmw_material_dibujo_nativo = false)");
    return;
  }
  uint64_t por_camino[kCaminos] = {};
  uint64_t nativas = 0;
  for (uint32_t c = 0; c < (1u << kCaminos); ++c) {
    const uint64_t k = g_por_combinacion[c].exchange(0, std::memory_order_relaxed);
    nativas += k;
    for (uint32_t b = 0; b < kCaminos; ++b) {
      if (c & (1u << b)) {
        por_camino[b] += k;
      }
    }
  }
  uint64_t originales[kMotivos];
  uint64_t total_originales = 0;
  for (uint32_t m = 0; m < kMotivos; ++m) {
    originales[m] = g_originales[m].exchange(0, std::memory_order_relaxed);
    total_originales += originales[m];
  }
  const uint64_t ns_n = g_ns_nativa.exchange(0, std::memory_order_relaxed);
  const uint64_t k_n = g_muestras_nativa.exchange(0, std::memory_order_relaxed);
  const uint64_t ns_o = g_ns_original.exchange(0, std::memory_order_relaxed);
  const uint64_t k_o = g_muestras_original.exchange(0, std::memory_order_relaxed);
  const double us_n = k_n ? double(ns_n) / double(k_n) / 1000.0 : 0.0;
  const double us_o = k_o ? double(ns_o) / double(k_o) / 1000.0 : 0.0;
  const double llamadas_s = double(nativas + total_originales) / 10.0;
  const double ahorro_ms_s = (k_n && k_o) ? (us_o - us_n) * double(nativas) / 10.0 / 1000.0 : 0.0;
  std::string caminos;
  std::string comprobadas;
  for (uint32_t b = 0; b < kCaminos; ++b) {
    caminos += fmt::format("{}{} {}", b ? ", " : "", kNombresCamino[b], por_camino[b]);
    comprobadas += fmt::format("{}{} {}", b ? ", " : "", kNombresCamino[b],
                               g_comprobadas_camino[b].load(std::memory_order_relaxed));
  }
  NFSMW_INFORME_DIFERIDO(
      "[material_dibujo] ultimos 10 s: {:.0f} llamadas/s; {} en nativo ({}), {} por la original (apagada {}, "
      "comprobacion {}, medida {}); nativa {:.3f} us/llamada ({} cronometradas), original {:.3f} us/llamada ({}) con "
      "todo lo que llaman: ahorro {:.2f} ms/s; comprobadas contra la copia literal de la original desde el arranque: "
      "{} ({}; sin comparar {}){}",
      llamadas_s, nativas, caminos, total_originales, originales[kPorApagada], originales[kPorComprobacion],
      originales[kPorMedida], us_n, k_n, us_o, k_o, ahorro_ms_s, g_comprobadas.load(std::memory_order_relaxed),
      comprobadas, g_saltadas.load(std::memory_order_relaxed),
      g_apagado.load(std::memory_order_relaxed) ? " | APAGADA por diferencia" : "");
}

std::string Hex(const uint8_t* bytes, uint32_t n) {
  static const char kDigitos[] = "0123456789ABCDEF";
  std::string s;
  for (uint32_t i = 0; i < n; ++i) {
    s += kDigitos[bytes[i] >> 4];
    s += kDigitos[bytes[i] & 15];
  }
  return s;
}

std::string Diferencia(const Foto& a, const Foto& b) {
  if (a.que != b.que || a.destino != b.destino) {
    return fmt::format("llamada {}/0x{:08X} frente a {}/0x{:08X}", a.que, a.destino, b.que, b.destino);
  }
  for (uint32_t i = 0; i < 14; ++i) {
    if (a.r[i] != b.r[i]) {
      return fmt::format("{} 0x{:X} frente a 0x{:X}", kNombresR[i], a.r[i], b.r[i]);
    }
  }
  if (a.lr != b.lr) {
    return fmt::format("lr 0x{:X} frente a 0x{:X}", a.lr, b.lr);
  }
  for (uint32_t i = 0; i < 14; ++i) {
    if (a.f[i] != b.f[i]) {
      return fmt::format("f{} 0x{:016X} frente a 0x{:016X}", i, a.f[i], b.f[i]);
    }
  }
  for (uint32_t i = 0; i < 14; ++i) {
    if (std::memcmp(a.v + 16 * i, b.v + 16 * i, 16) != 0) {
      return fmt::format("v{} {} frente a {}", i, Hex(a.v + 16 * i, 16), Hex(b.v + 16 * i, 16));
    }
  }
  if (a.csr != b.csr) {
    return fmt::format("FPCR 0x{:X} frente a 0x{:X}", a.csr, b.csr);
  }
  if (a.ultimo_indirecto != b.ultimo_indirecto) {
    return fmt::format("ultimo indirecto 0x{:X} frente a 0x{:X}", a.ultimo_indirecto, b.ultimo_indirecto);
  }
  if (a.memoria != b.memoria) {
    return fmt::format("la memoria escrita hasta ahi (suma 0x{:016X} frente a 0x{:016X})", a.memoria, b.memoria);
  }
  return std::string();
}

[[gnu::noinline]] void Comprobar(PPCContext& ctx, uint8_t* base) {
  Zonas z;
  if (g_comprobando.exchange(true, std::memory_order_acquire)) {
    Sumar(g_saltadas, uint64_t(1));
    Sumar(g_originales[kPorComprobacion], uint64_t(1));
    __imp__sub_82451558(ctx, base);
    return;
  }
  if (!CalcularZonas(ctx, z)) {
    g_comprobando.store(false, std::memory_order_release);
    Sumar(g_saltadas, uint64_t(1));
    Sumar(g_originales[kPorComprobacion], uint64_t(1));
    __imp__sub_82451558(ctx, base);
    return;
  }
  Grabacion& copia = g_copia;
  Grabacion& nativa = g_nativa;
  z.Copiar(base, g_antes);
  const PPCContext entrada = ctx;
  const auto volver = [&]() {
    z.Restaurar(base, g_antes);
    ctx = entrada;
    ctx.fpscr.setcsr(ctx.fpscr.csr);  // the real FPCR, like the copy's
  };
  t_zonas = &z;
  t_base = base;
  copia.n = 0;
  copia.sin_fija = false;
  t_grabacion = &copia;
  CopiaMaterialDibujo<Grabador>(ctx, base);
  Fotografiar(ctx, copia.salida);
  z.Copiar(base, g_mem_copia);
  volver();
  nativa.n = 0;
  nativa.sin_fija = false;
  t_grabacion = &nativa;
  const uint32_t camino = Nativa<Grabador>(ctx, base);
  Fotografiar(ctx, nativa.salida);
  z.Copiar(base, g_mem_nativa);
  volver();
  t_grabacion = nullptr;

  std::string que;
  uint32_t donde = 0;
  if (copia.n != nativa.n) {
    que = fmt::format("{} llamadas frente a {}", copia.n, nativa.n);
  } else if (copia.n <= kMaxLlamadas) {
    for (uint32_t k = 0; k < copia.n && que.empty(); ++k) {
      que = Diferencia(copia.llamadas[k], nativa.llamadas[k]);
      donde = k + 1;
    }
    if (que.empty()) {
      que = Diferencia(copia.salida, nativa.salida);
      donde = 0;
    }
    if (que.empty()) {
      uint32_t o = 0;
      for (uint32_t i = 0; i < z.n && que.empty(); ++i) {
        for (uint32_t b = 0; b < z.bytes[i]; ++b) {
          if (g_mem_copia[o + b] != g_mem_nativa[o + b]) {
            const uint32_t m = z.bytes[i] - b < 8u ? z.bytes[i] - b : 8u;
            que = fmt::format("memoria en 0x{:08X} (zona {} +{}): original {} nativa {}", z.direccion[i] + b, i, b,
                              Hex(g_mem_copia + o + b, m), Hex(g_mem_nativa + o + b, m));
            break;
          }
        }
        o += z.bytes[i];
      }
    }
  }
  const bool sin_comparar = copia.n > kMaxLlamadas || copia.sin_fija || nativa.sin_fija;
  g_comprobando.store(false, std::memory_order_release);
  __imp__sub_82451558(ctx, base);  // the real original, from the entry: its state is kept
  Sumar(g_originales[kPorComprobacion], uint64_t(1));
  if (sin_comparar) {
    Sumar(g_saltadas, uint64_t(1));
    return;
  }
  if (que.empty()) {
    const uint64_t total = g_comprobadas.load(std::memory_order_relaxed) + 1;
    g_comprobadas.store(total, std::memory_order_relaxed);
    for (uint32_t b = 0; b < kCaminos; ++b) {
      if (camino & (1u << b)) {
        const uint64_t k = g_comprobadas_camino[b].load(std::memory_order_relaxed) + 1;
        g_comprobadas_camino[b].store(k, std::memory_order_relaxed);
        if (k == kMinimoRaro && ((1u << b) & kCaminosRaros) != 0) {
          g_raros_listos.store(g_raros_listos.load(std::memory_order_relaxed) | (1u << b), std::memory_order_relaxed);
          REXLOG_INFO("[material_dibujo] camino {}: {} llamadas comprobadas contra la copia literal de la original, "
                      "0 diferencias",
                      kNombresCamino[b], kMinimoRaro);
        }
      }
    }
    if (total == kComprobaciones) {
      REXLOG_INFO("[material_dibujo] {} llamadas comprobadas contra la copia literal de la original (en cada llamada "
                  "que hace: r0-r13, lr, f0-f13, v0-v13, FPCR, ultimo indirecto y la memoria escrita; y la salida, la "
                  "pila, la cache y los globales de los estados), 0 diferencias: en nativo, y sigue comprobando 1 de "
                  "cada {}",
                  total, kPeriodo);
    }
    return;
  }
  g_apagado.store(true, std::memory_order_relaxed);
  REXLOG_ERROR("[material_dibujo] DIFERENCIA con la original ({}{}; camino 0x{:X}): entrada this 0x{:08X}, entradas "
               "0x{:08X}, banderas 0x{:08X}, pila 0x{:08X}. Camino nativo APAGADO para el resto de la sesion: se queda "
               "la original",
               que, donde ? fmt::format(", en la llamada {}", donde) : std::string(", a la salida"), camino,
               entrada.r3.u32, entrada.r4.u32, entrada.r5.u32, entrada.r1.u32);
}

// The rare paths this call may take, read from memory beforehand (it only decides whether the guard runs, so it
// may be wrong: the cache comparison is not repeated here).
uint32_t Predecir(const PPCContext& ctx, uint8_t* base) {
  const uint32_t yo = ctx.r3.u32;
  const uint32_t entradas = ctx.r4.u32;
  const uint32_t descripcion = L32(base, yo + 12);
  const uint32_t primera = L32(base, entradas);
  uint32_t c = 0;
  if (primera < 0x10000u || descripcion < 0x10000u) {
    return c;
  }
  if (L32(base, entradas + 16) == primera && L32(base, descripcion + 384) != 0) {
    c |= kCaminoFija;
  }
  if (L32(base, descripcion + 452) != 0 && L8(base, kByte452) != 0) {
    c |= kCaminoMaterial;
  }
  const uint32_t byte86 = L8(base, primera + 86);
  if (byte86 != 0) {
    c |= kCaminoMezcla;
  } else if (L8(base, kByteB9C) != 0) {
    c |= kCaminoB9C;
  }
  if (L32(base, descripcion + 536) != 0) {
    const uint32_t b82 = L8(base, primera + 82);
    if (b82 == 3) {
      c |= kCaminoEnteros;
    } else if (b82 != 0) {
      c |= kCaminoTiempo | kCaminoDivision;
    }
    if (L32(base, descripcion + 540) != 0) {
      c |= kCaminoMatriz;
    }
  }
  return c;
}

}  // namespace

void MaterialDibujo(PPCContext& ctx, uint8_t* base) {
  const uint64_t n = g_llamadas.load(std::memory_order_relaxed) + 1;
  g_llamadas.store(n, std::memory_order_relaxed);
  if ((n & (kPeriodo - 1)) == 0) [[unlikely]] {
    Informe();
  }
  if (!Activo() || g_apagado.load(std::memory_order_relaxed)) [[unlikely]] {
    Sumar(g_originales[kPorApagada], uint64_t(1));
    __imp__sub_82451558(ctx, base);
    return;
  }
  if (n <= kComprobaciones || (n & (kPeriodo - 1)) == 0) [[unlikely]] {
    Comprobar(ctx, base);
    return;
  }
  if (g_raros_abiertos.load(std::memory_order_relaxed)) [[unlikely]] {
    const uint32_t pendientes = kCaminosRaros & ~g_raros_listos.load(std::memory_order_relaxed);
    if (pendientes == 0 || n > kVentanaRaros) {
      g_raros_abiertos.store(false, std::memory_order_relaxed);
    } else if ((Predecir(ctx, base) & pendientes) != 0) {
      Comprobar(ctx, base);
      return;
    }
  }
  if ((n & (kMedidaOriginal - 1)) == kMedidaOriginal / 2) [[unlikely]] {
    const int64_t t0 = AhoraNs();
    __imp__sub_82451558(ctx, base);
    Sumar(g_ns_original, uint64_t(AhoraNs() - t0));
    Sumar(g_muestras_original, uint64_t(1));
    Sumar(g_originales[kPorMedida], uint64_t(1));
    return;
  }
  if ((n & 15) == 8) [[unlikely]] {
    const int64_t t0 = AhoraNs();
    const uint32_t c = Nativa<Reales>(ctx, base);
    Sumar(g_ns_nativa, uint64_t(AhoraNs() - t0));
    Sumar(g_muestras_nativa, uint64_t(1));
    AnotarCamino(c);
    return;
  }
  AnotarCamino(Nativa<Reales>(ctx, base));
}

}  // namespace nfsmw::material_dibujo_nativo

// The two calls in the generated code go to sub_82451558 (its address is named here, so tools/llamadas_directas.py
// leaves them as sub_).
REX_HOOK_RAW(sub_82451558) {  // material of each draw
  nfsmw::material_dibujo_nativo::MaterialDibujo(ctx, base);
}
