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

#include "mms_zip_extractor.h"

#include <fcntl.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unistd.h>

#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
    constexpr size_t BUFFER_SIZE = 4 * 1024; // 4 kB
    constexpr size_t MAX_NAME_SIZE = 256;
}
int32_t MmsZipExtractor::ExtractZip(const std::string &zipFile, const std::string &outputDir, uint64_t modelSize)
{
    // 1. check space
    uint64_t requiredSpace = FileUtils::GetRequiredDiskSpace(zipFile, modelSize);
    int32_t ret = FileUtils::CheckAvailDiskSpace(zipFile, requiredSpace);
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK),
        static_cast<int32_t>(MMSError::E_NO_DISK_SPACE), "Insufficient disk space for download");
    unzFile archive = unzOpen(zipFile.c_str());
    MMS_CHECK_RETURN_LOGE(archive, static_cast<int32_t>(MMSError::E_ZIP_FAULT), "Failed to open zip archive");
    if (unzGoToFirstFile(archive) != UNZ_OK) {
        MMS_LOGE("Failed to go to the first file in the archive");
        unzClose(archive);
        return static_cast<int32_t>(MMSError::E_ZIP_FAULT);
    }
    do {
        std::vector<char> filename(MAX_NAME_SIZE);
        unz_file_info fileInfo;
        if (unzGetCurrentFileInfo(archive, &fileInfo, filename.data(), filename.size(), nullptr, 0, nullptr, 0) !=
            UNZ_OK) {
            MMS_LOGE("Failed to get file info or open file inside zip");
            ret = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }
        std::string fullPath = FileUtils::WeaklyCanonical(outputDir + "/" + filename.data());
        std::string canonicalOutputDir = FileUtils::WeaklyCanonical(outputDir);
        std::string canonicalFullPath = FileUtils::WeaklyCanonical(fullPath);
        if (!canonicalOutputDir.empty() && canonicalOutputDir.back() != '/') {
            canonicalOutputDir += '/';
        }
        if (canonicalFullPath.substr(0, canonicalOutputDir.size()) != canonicalOutputDir) {
            MMS_LOGE("Invalid file path, possible path traversal attack");
            ret = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }
        int err = unzOpenCurrentFile(archive);
        if (err != UNZ_OK) {
            MMS_LOGE("Failed to open file inside zip, err:%{public}d", err);
            ret = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }
        if (!WriteToFile(archive, canonicalFullPath, filename.data())) {
            MMS_LOGE("Failed to write file");
            ret = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            unzCloseCurrentFile(archive);
            break;
        }
        unzCloseCurrentFile(archive);
    } while (unzGoToNextFile(archive) == UNZ_OK);
    unzClose(archive);
    return ret;
}

bool MmsZipExtractor::WriteToFile(unzFile archive, const std::string &fullPath, const std::string &filename)
{
    std::string normalizeFullPath = FileUtils::WeaklyCanonical(fullPath);
    MMS_CHECK_RETURN_LOGE(FileUtils::IsValidPath(normalizeFullPath), false, "Path is invalid for write to file.");
    MMS_LOGI("Extracting file");
    std::ofstream outFile(normalizeFullPath, std::ios::binary | std::ios::out | std::ios::trunc);
    MMS_CHECK_RETURN_LOGE(outFile.is_open(), false, "Failed to open output file.");

    if (!FileUtils::ChmodFileOrDir(normalizeFullPath, MODEL_FILE_PERMISSION)) {
        MMS_LOGW("Chmod file failed; file may not be accessible with expected permissions.");
    }
    
    std::vector<char> buffer(BUFFER_SIZE);
    int bytesRead = 0;
    while (true) {
        bytesRead = unzReadCurrentFile(archive, buffer.data(), buffer.size());
        if (bytesRead > 0) {
            outFile.write(buffer.data(), bytesRead);
            if (!outFile) {
                MMS_LOGE("Error writing file");
                outFile.close();
                return false;
            }
        } else if (bytesRead == 0) {
            break;
        } else if (bytesRead < 0) {
            MMS_LOGE("Error reading file");
            outFile.close();
            return false;
        }
    }
    outFile.close();
    return true;
}
}  // namespace ModelManagerService
}  // namespace OHOS
