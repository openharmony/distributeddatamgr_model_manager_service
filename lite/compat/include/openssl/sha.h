/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Compatibility shim mapping the OpenSSL SHA-256 API used by
// mms_sha256_hasher.cpp onto mbedtls on lite (liteos_a).

#ifndef MMS_LITE_OPENSSL_SHA_H
#define MMS_LITE_OPENSSL_SHA_H

#include <cstddef>
#include <cstdint>

#include "mbedtls/sha256.h"

constexpr int SHA256_DIGEST_LENGTH = 32;
constexpr int SHA256_CBLOCK = 64;

struct SHA256_CTX {
    mbedtls_sha256_context mbedCtx;
};

inline int SHA256_Init(SHA256_CTX *ctx)
{
    mbedtls_sha256_init(&ctx->mbedCtx);
    return mbedtls_sha256_starts(&ctx->mbedCtx, 0);
}

inline int SHA256_Update(SHA256_CTX *ctx, const void *data, size_t len)
{
    return mbedtls_sha256_update(&ctx->mbedCtx, static_cast<const unsigned char *>(data), len);
}

inline int SHA256_Final(unsigned char *md, SHA256_CTX *ctx)
{
    int ret = mbedtls_sha256_finish(&ctx->mbedCtx, md);
    mbedtls_sha256_free(&ctx->mbedCtx);
    return ret;
}

#endif // MMS_LITE_OPENSSL_SHA_H
