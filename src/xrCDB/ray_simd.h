#pragma once

#if defined(XR_ARCHITECTURE_X86) || defined(XR_ARCHITECTURE_X64) || defined(XR_ARCHITECTURE_E2K) || defined(XR_ARCHITECTURE_PPC64)
#include <xmmintrin.h>
#elif defined(XR_ARCHITECTURE_ARM) || defined(XR_ARCHITECTURE_ARM64)
// Parallel rays on a box face rely on SSE min/max selecting the second operand for NaN.
#define SSE2NEON_PRECISE_MINMAX 1
#include "sse2neon/sse2neon.h"
#elif defined(XR_ARCHITECTURE_RISCV)
#include "sse2rvv/sse2rvv.h"
#else
#error Add your platform here
#endif

namespace CDB
{
inline bool UseRaySIMD()
{
#ifdef XR_ARCHITECTURE_ARM64
    return true;
#else
    return CPU::HasSSE;
#endif
}
}
