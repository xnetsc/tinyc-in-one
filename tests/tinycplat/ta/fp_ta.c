// SPDX-License-Identifier: BSD-2-Clause
/* fp_ta.c - the tinycsec FP proof TA.  Two commands, both
 * answered by real FP/SIMD work inside the TA:
 *
 *   FP_COMPUTE (0): param[0] is a value in/out carrying a
 *   binary64 operand x as a bit pattern (a = low word, b =
 *   high word); param[1] is a value input carrying the second
 *   operand y the same way.  The TA computes x*x + y*y with
 *   the scalar FP unit and returns the result's bit pattern
 *   in param[0].  param[2] and param[3] are value outputs: a
 *   NEON float32x4 fused multiply-add over exact binary
 *   fractions, the four result lanes carried as bit patterns
 *   (param[2] = lanes 0 and 1 in a and b, param[3] = lanes 2
 *   and 3).
 *
 *   SUM_MEMREF (1): param[0] is an input memory reference,
 *   param[1] an output memory reference; the TA writes the
 *   64-bit byte sum of the input at the start of the output.
 *
 * Every operand and result is an exact binary fraction, so
 * the expected answers are exact bit patterns with no
 * rounding ambiguity.
 */
#include <arm_neon.h>
#include <string.h>
#include <tee_internal_api.h>

#define CMD_FP_COMPUTE	0
#define CMD_SUM_MEMREF	1

TEE_Result TA_CreateEntryPoint(void)
{
	return TEE_SUCCESS;
}

void TA_DestroyEntryPoint(void)
{
}

TEE_Result TA_OpenSessionEntryPoint(uint32_t param_types,
				    TEE_Param params[4],
				    void **session_ctx)
{
	(void)param_types;
	(void)params;
	(void)session_ctx;
	return TEE_SUCCESS;
}

void TA_CloseSessionEntryPoint(void *session_ctx)
{
	(void)session_ctx;
}

static uint64_t value_bits(const TEE_Param *p)
{
	return ((uint64_t)p->value.b << 32) | p->value.a;
}

static void bits_value(TEE_Param *p, uint64_t bits)
{
	p->value.a = (uint32_t)bits;
	p->value.b = (uint32_t)(bits >> 32);
}

static TEE_Result fp_compute(uint32_t param_types, TEE_Param params[4])
{
	static const float v_in[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
	static const float w_in[4] = { 0.5f, 0.25f, 0.125f, 0.0625f };
	static const float u_in[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
	uint64_t xb, yb, db;
	uint32_t fb[4];
	float fo[4];
	double x, y, d;
	float32x4_t v, w, u, r;

	if (TEE_PARAM_TYPE_GET(param_types, 0) != TEE_PARAM_TYPE_VALUE_INOUT ||
	    TEE_PARAM_TYPE_GET(param_types, 1) != TEE_PARAM_TYPE_VALUE_INPUT ||
	    TEE_PARAM_TYPE_GET(param_types, 2) != TEE_PARAM_TYPE_VALUE_OUTPUT ||
	    TEE_PARAM_TYPE_GET(param_types, 3) != TEE_PARAM_TYPE_VALUE_OUTPUT)
		return TEE_ERROR_BAD_PARAMETERS;

	xb = value_bits(&params[0]);
	yb = value_bits(&params[1]);
	memcpy(&x, &xb, sizeof(x));
	memcpy(&y, &yb, sizeof(y));
	d = x * x + y * y;
	memcpy(&db, &d, sizeof(db));
	bits_value(&params[0], db);

	v = vld1q_f32(v_in);
	w = vld1q_f32(w_in);
	u = vld1q_f32(u_in);
	r = vfmaq_f32(u, v, w);
	vst1q_f32(fo, r);
	memcpy(fb, fo, sizeof(fb));
	params[2].value.a = fb[0];
	params[2].value.b = fb[1];
	params[3].value.a = fb[2];
	params[3].value.b = fb[3];
	return TEE_SUCCESS;
}

static TEE_Result sum_memref(uint32_t param_types, TEE_Param params[4])
{
	const uint8_t *in;
	uint64_t sum = 0;
	size_t i;

	if (TEE_PARAM_TYPE_GET(param_types, 0) != TEE_PARAM_TYPE_MEMREF_INPUT ||
	    TEE_PARAM_TYPE_GET(param_types, 1) != TEE_PARAM_TYPE_MEMREF_OUTPUT)
		return TEE_ERROR_BAD_PARAMETERS;
	if (params[1].memref.size < sizeof(uint64_t))
		return TEE_ERROR_SHORT_BUFFER;
	in = params[0].memref.buffer;
	for (i = 0; i < params[0].memref.size; i++)
		sum += in[i];
	memcpy(params[1].memref.buffer, &sum, sizeof(sum));
	return TEE_SUCCESS;
}

TEE_Result TA_InvokeCommandEntryPoint(void *session_ctx, uint32_t cmd_id,
				      uint32_t param_types,
				      TEE_Param params[4])
{
	(void)session_ctx;
	switch (cmd_id) {
	case CMD_FP_COMPUTE:
		return fp_compute(param_types, params);
	case CMD_SUM_MEMREF:
		return sum_memref(param_types, params);
	default:
		return TEE_ERROR_NOT_SUPPORTED;
	}
}
