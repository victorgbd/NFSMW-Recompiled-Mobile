/**
 * @file        ppc/fma.h
 * @brief       PARCHE LOCAL - Xbox One: fused multiply-add for the PPC fmadd family without FMA3
 *
 * The generated code (fmadd, fmadds, fmsub, fnmadd... in codegen/builders/floating_point.cpp) and the
 * native rewrites in the app used std::fma. With FMA3 (Intel/AMD PCs) or on ARM that is one instruction.
 * The Xbox One's Jaguar (-march=btver2) has no FMA, so the compiler turns std::fma into a call to the
 * CRT's fma(), and ucrtbase emulates it in software: it changes the rounding mode with fesetround twice
 * per call and does the exact arithmetic by hand. Profile of a race on the console (2026-12-12): that
 * emulation was ~32 % of the thread that prepares the frames (F800002C) and ~50 % of the audio thread
 * (F80000B4).
 *
 * The fast path gives the same bits as the fused operation. If a and b are both representable as float
 * (24-bit significands), their product needs at most 48 bits and is exact in a double, with no overflow
 * or underflow (float range squared fits in double range). Then a * b + c has a single rounding, of the
 * exact a*b+c, which is what fma computes, in the current rounding mode. Single-precision PPC code (the
 * fmadds family, almost all of the game's math) always takes it. Otherwise (a true double, NaN, a value
 * out of float range) it falls back to std::fma.
 */

#pragma once

#include <cmath>

namespace rex::ppc {

#if defined(__FMA__) || defined(__aarch64__) || defined(_M_ARM64)

inline double fused_mul_add(double a, double b, double c) noexcept {
  return std::fma(a, b, c);
}

#else

inline double fused_mul_add(double a, double b, double c) noexcept {
  if (static_cast<double>(static_cast<float>(a)) == a && static_cast<double>(static_cast<float>(b)) == b)
      [[likely]] {
    return a * b + c;
  }
  return std::fma(a, b, c);
}

#endif

}  // namespace rex::ppc
