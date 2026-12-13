/* SPDX-License-Identifier: GPL-2.0-only */
#include <console/console.h>
#include <string.h>
#include "air72.h"
/* Private, pre-DRAM SHA-256 implementation from the pinned vboot tree. */
#include <2sha.h>

void air72_verify_mrc(const void *code, size_t bytes)
{
	static const uint8_t expected[32] = {
		0x96,0xb1,0x5a,0xae,0x46,0xf4,0xba,0x8b,0x59,0x68,0x5b,0x5b,0x93,0x73,0x50,0xb3,
		0x18,0x50,0xca,0x40,0x08,0x06,0xea,0x42,0x52,0xee,0x5d,0x74,0x9e,0x78,0x06,0x31
	};
	uint8_t hash[32];
	struct vb2_sha256_context ctx;
	if ((uintptr_t)code != 0xfffa0000u || bytes != 0x3669c)
		die("Air72: wrong MRC placement");
	vb2_sha256_init(&ctx, VB2_HASH_SHA256);
	vb2_sha256_update(&ctx, code, bytes);
	vb2_sha256_finalize(&ctx, hash, VB2_HASH_SHA256);
	if (memcmp(hash, expected, sizeof(hash)))
		die("Air72: unrecognized MRC");
}
