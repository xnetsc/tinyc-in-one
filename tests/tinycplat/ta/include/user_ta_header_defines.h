/* SPDX-License-Identifier: BSD-2-Clause */
/* The tinycsec FP proof TA: a real OP-TEE 4.7.0 trusted
 * application, built with the core's own TA dev kit and loaded
 * by the core through the standard REE filesystem path. */

#ifndef __USER_TA_HEADER_DEFINES_H
#define __USER_TA_HEADER_DEFINES_H

#define TA_UUID			{ 0x17701770, 0x2abc, 0x4e5f, \
				  { 0x9a, 0x11, 0x22, 0x33, 0x44, \
				    0x55, 0x66, 0x77 } }

#define TA_FLAGS		(TA_FLAG_SINGLE_INSTANCE | \
				 TA_FLAG_MULTI_SESSION)

#define TA_STACK_SIZE		(16 * 1024)
#define TA_DATA_SIZE		(32 * 1024)

#define TA_VERSION		"1.0"

#define TA_DESCRIPTION		"tinycsec FP/SIMD proof TA"

#endif /*__USER_TA_HEADER_DEFINES_H*/
