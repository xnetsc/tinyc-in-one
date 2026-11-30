/* gate probe: _mm_hadd_ps is an SSE3 op2 builtin; at the
   default march (SSE/SSE2) the compiler must reject it naming
   SSE3, at -march=x86-64-v2 it must compile and run */
#include <immintrin.h>
#include <stdio.h>
int main(void) {
    __m128 a = _mm_setr_ps(1, 2, 3, 4), b = _mm_setr_ps(10, 20, 30, 40);
    float o[4];
    _mm_storeu_ps(o, _mm_hadd_ps(a, b));
    if (o[0] != 3 || o[1] != 7 || o[2] != 30 || o[3] != 70)
        return 1;
    printf("gate_sse3 ok\n");
    return 0;
}
