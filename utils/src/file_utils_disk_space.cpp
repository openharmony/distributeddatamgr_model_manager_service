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

// Free space a package needs on the standard system: a fixed rule that does not depend on the
// content of the package (twice the model size limit plus a reserve, minus the part of the
// package that is already on disk). The small system derives the need from the content of the
// package instead (lite_adapter/port/file_utils_disk_space_lite.cpp).

#include "file_utils.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int64_t MODEL_SIZE_BUFFER_FACTOR = 2; // downloaded size must not exceed 2x model size + reserved buffer
constexpr uint64_t ONE_MB_SIZE = 1024 * 1024;
}  // namespace

uint64_t FileUtils::GetRequiredDiskSpace(const std::string &downloadPath, uint64_t modelSize)
{
    uint64_t downloadedSize;
    uint64_t reservedSize = 500 * ONE_MB_SIZE;  // 500M
    if (CheckModelDownloadFile(downloadPath, downloadedSize) != static_cast<int32_t>(MMSError::E_OK)) {
        downloadedSize = 0;
    }
    // Check for overflow before multiplication
    if (modelSize > reservedSize) {
        MMS_LOGE("Model size too large, overflow risk");
        return 0;
    }
    // Zip file + unzip file size
    if (downloadedSize > modelSize * MODEL_SIZE_BUFFER_FACTOR + reservedSize) {
        MMS_LOGE("Downloaded size is larger than required space.");
        return 0;
    }

    return modelSize * MODEL_SIZE_BUFFER_FACTOR + reservedSize - downloadedSize;
}
}  // namespace ModelManagerService
}  // namespace OHOS
