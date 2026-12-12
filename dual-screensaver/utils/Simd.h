#pragma once
// SSE2 fast paths are compiled on x86 only. Elsewhere (Apple Silicon, ARM Linux) the scalar
// loop that finishes each SSE2 loop handles every pixel and gives the same colors.
#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define DS_HAVE_SSE2 1
#include <emmintrin.h>
#else
#define DS_HAVE_SSE2 0
#endif
