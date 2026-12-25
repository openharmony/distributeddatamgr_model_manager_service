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

// Free space a package needs on the small system: the content of the package plus a headroom, read
// from the central directory of the archive. The small system has little storage and cannot keep
// the fixed reserve of the standard system (utils/src/file_utils_disk_space.cpp): a package is
// installed whenever the free space is enough for its content.

#include "file_utils.h"

#include <cstdint>

#include "mms_logger.h"
#include "unzip.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
// Space kept free on top of the content of the package: the file system rounds every file up to
// whole blocks, and the service records the installation after the extraction.
constexpr uint64_t DISK_SPACE_HEADROOM = 1024 * 1024;
// Largest content size the need can be computed for (the headroom is added without overflow).
constexpr uint64_t MAX_CONTENT_SIZE = UINT64_MAX - DISK_SPACE_HEADROOM;
}  // namespace

uint64_t FileUtils::GetRequiredDiskSpace(const std::string &downloadPath, uint64_t modelSize)
{
    // The model size limit belongs to the fixed rule of the standard system only.
    (void)modelSize;
    uint64_t contentSize = 0;
    unzFile archive = unzOpen(downloadPath.c_str());
    if (archive == nullptr) {
        // The caller opens the archive right after this check and reports the archive error. The
        // headroom alone keeps the need valid: a need of 0 would refuse the package for lack of space.
        return DISK_SPACE_HEADROOM;
    }
    unz_global_info64 globalInfo;
    if (unzGetGlobalInfo64(archive, &globalInfo) == UNZ_OK && unzGoToFirstFile(archive) == UNZ_OK) {
        do {
            unz_file_info64 fileInfo;
            if (unzGetCurrentFileInfo64(archive, &fileInfo, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK) {
                break;
            }
            if (fileInfo.uncompressed_size > MAX_CONTENT_SIZE - contentSize) {
                contentSize = MAX_CONTENT_SIZE;
                break;
            }
            contentSize += fileInfo.uncompressed_size;
        } while (unzGoToNextFile(archive) == UNZ_OK);
    }
    unzClose(archive);
    MMS_LOGI("Content of the package: %{public}llu bytes, headroom: %{public}llu bytes",
        static_cast<unsigned long long>(contentSize), static_cast<unsigned long long>(DISK_SPACE_HEADROOM));
    return contentSize + DISK_SPACE_HEADROOM;
}
}  // namespace ModelManagerService
}  // namespace OHOS
