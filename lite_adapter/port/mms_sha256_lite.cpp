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

// Lite SHA-256 implementation backed by mbedtls (replacing OpenSSL).

#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

#include "mbedtls/sha256.h"

#include "file_utils.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "mms_sha256_hasher.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
constexpr size_t HASH_BUFFER_SIZE = 64 * 1024;
constexpr int SHA256_HEX_WIDTH = 2;
constexpr size_t SHA256_DIGEST_LEN = 32;
}

std::string MmsSha256FileHasher::ToHexString(const std::vector<unsigned char> &bytes)
{
    std::ostringstream oss;
    for (unsigned char b : bytes) {
        oss << std::hex << std::setw(SHA256_HEX_WIDTH) << std::setfill('0') << static_cast<int>(b);
    }
    return oss.str();
}

int32_t MmsSha256FileHasher::Calculate(const std::string &filePath, std::string &hashOut)
{
    hashOut.clear();
    // Same checks and error codes as the standard-system implementation (mms_sha256_hasher.cpp).
    std::string realPath = FileUtils::ValidRealPath(filePath);
    if (realPath.empty()) {
        MMS_LOGE("FilePath is not valid");
        return static_cast<int32_t>(MMSError::MANAGE_E_INVALID_FILE_PATH);
    }

    std::ifstream file(realPath, std::ios::binary);
    if (!file.is_open()) {
        MMS_LOGE("Failed to open file");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_NOT_FOUND);
    }

    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    if (mbedtls_sha256_starts(&ctx, 0) != 0) {
        MMS_LOGE("SHA256 start failed");
        mbedtls_sha256_free(&ctx);
        return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_INIT_FAILED);
    }

    std::vector<char> buffer(HASH_BUFFER_SIZE);
    while (file.good()) {
        file.read(buffer.data(), buffer.size());
        std::streamsize read = file.gcount();
        if (read > 0 &&
            mbedtls_sha256_update(&ctx, reinterpret_cast<const unsigned char *>(buffer.data()),
                read) != 0) {
            MMS_LOGE("SHA256 update failed");
            mbedtls_sha256_free(&ctx);
            return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_UPDATE_FAILED);
        }
    }
    if (file.bad()) {
        MMS_LOGE("File stream error");
        mbedtls_sha256_free(&ctx);
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    }

    std::vector<unsigned char> hash(SHA256_DIGEST_LEN);
    if (mbedtls_sha256_finish(&ctx, hash.data()) != 0) {
        MMS_LOGE("SHA256 finish failed");
        mbedtls_sha256_free(&ctx);
        return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_FINAL_FAILED);
    }
    mbedtls_sha256_free(&ctx);

    hashOut = ToHexString(hash);
    return static_cast<int32_t>(MMSError::E_OK);
}

} // namespace ModelManagerService
} // namespace OHOS
