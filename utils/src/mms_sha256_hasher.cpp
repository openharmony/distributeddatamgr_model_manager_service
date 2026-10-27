/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#include "mms_sha256_hasher.h"

#include <fstream>
#include <iomanip>
#include <sstream>

#include <openssl/sha.h>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"
namespace OHOS {
namespace ModelManagerService {
const size_t HASH_BUFFER_SIZE = 4096;
const size_t HEX_CHARS_PER_BYTE = 2;

int32_t MmsSha256FileHasher::Calculate(const std::string& filePath, std::string& hashOut)
{
    hashOut.clear();
    std::string realPath = FileUtils::ValidRealPath(filePath);
    if (realPath.empty()) {
        MMS_LOGE("FilePath is not valid");
        return static_cast<int32_t>(MMSError::MANAGE_E_INVALID_FILE_PATH);
    }
    std::ifstream file(realPath, std::ios::binary);
    if (!file.is_open()) {
        MMS_LOGE("Filed to open file");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_NOT_FOUND);
    }
    SHA256_CTX ctx;
    if (SHA256_Init(&ctx) != 1) {
        MMS_LOGE("SHA256_Init failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_INIT_FAILED);
    }
    
    std::vector<unsigned char> buffer(HASH_BUFFER_SIZE);
    while (file.read(reinterpret_cast<char*>(buffer.data()), HASH_BUFFER_SIZE)) {
        if (SHA256_Update(&ctx, buffer.data(), HASH_BUFFER_SIZE) != 1) {
            MMS_LOGE("SHA256_Update failed");
            return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_UPDATE_FAILED);
        }
    }
    const size_t remaining = static_cast<size_t>(file.gcount());
    if (remaining > 0) {
        if (SHA256_Update(&ctx, buffer.data(), remaining) != 1) {
            MMS_LOGE("SHA256_Update failed (process remain)");
            return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_UPDATE_FAILED);
        }
    }
    if (file.bad()) {
        MMS_LOGE("File stream error");
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_READ_FAILED);
    }
    std::vector<unsigned char> hashBytes(SHA256_DIGEST_LENGTH);
    if (SHA256_Final(hashBytes.data(), &ctx) != 1) {
        MMS_LOGE("SHA256_Final failed");
        return static_cast<int32_t>(MMSError::MANAGE_E_SHA256_FINAL_FAILED);
    }

    hashOut = ToHexString(hashBytes);
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string MmsSha256FileHasher::ToHexString(const std::vector<unsigned char>& bytes)
{
    std::stringstream ss;
    ss << std::hex << std::setfill('0');
    for (unsigned char b : bytes) {
        ss << std::setw(HEX_CHARS_PER_BYTE) << static_cast<int>(b);
    }
    return ss.str();
}
}  // namespace ModelManagerService
}  // namespace OHOS