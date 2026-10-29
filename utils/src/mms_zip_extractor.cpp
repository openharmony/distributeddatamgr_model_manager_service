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
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

#include "common.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
    constexpr size_t BUFFER_SIZE = 4 * 1024; // 4 kB
    constexpr size_t MAX_NAME_SIZE = 1024;
    constexpr uint32_t UNIX_FILE_TYPE_MASK = 0170000;
    constexpr uint32_t UNIX_SYMLINK_FLAG = 0120000;
    constexpr int UNIX_ATTR_SHIFT = 16;
    const std::string TEMP_FILE_SUFFIX = ".mms_tmp";

    // Reads the current entry name into a NUL-terminated buffer. The buffer is allocated
    // according to the real name length reported by minizip, so an over-long entry name
    // can never be read without a terminating '\0'.
    bool ReadEntryName(unzFile archive, const unz_file_info &fileInfo, std::string &name)
    {
        if (fileInfo.size_filename == 0 || fileInfo.size_filename > MAX_NAME_SIZE) {
            MMS_LOGE("Invalid zip entry name length: %{public}lu",
                static_cast<unsigned long>(fileInfo.size_filename));
            return false;
        }
        size_t nameSize = static_cast<size_t>(fileInfo.size_filename);
        std::vector<char> buffer(nameSize + 1, 0);
        if (unzGetCurrentFileInfo(archive, nullptr, buffer.data(), nameSize,
                nullptr, 0, nullptr, 0) != UNZ_OK) {
            MMS_LOGE("Failed to read zip entry name");
            return false;
        }
        name.assign(buffer.data(), nameSize);
        return true;
    }

    bool IsSymlinkEntry(const unz_file_info &fileInfo, const std::string &name)
    {
        if (name.back() == '/') {
            return false;
        }
        mode_t mode = static_cast<mode_t>((fileInfo.external_fa >> UNIX_ATTR_SHIFT) & 0xFFFF);
        return (mode & UNIX_FILE_TYPE_MASK) == UNIX_SYMLINK_FLAG;
    }

    bool IsDirectoryEntry(const unz_file_info &fileInfo, const std::string &name)
    {
        if (!name.empty() && name.back() == '/') {
            return true;
        }
        mode_t mode = static_cast<mode_t>((fileInfo.external_fa >> UNIX_ATTR_SHIFT) & 0xFFFF);
        return S_ISDIR(mode);
    }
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

    int32_t result = static_cast<int32_t>(MMSError::E_OK);
    uint64_t totalExtracted = 0;
    std::string canonicalOutputDir = FileUtils::WeaklyCanonical(outputDir);
    if (!canonicalOutputDir.empty() && canonicalOutputDir.back() != '/') {
        canonicalOutputDir += '/';
    }

    do {
        unz_file_info fileInfo;
        std::string entryName;
        // Only query the metadata here; the name itself is read with a correctly sized buffer.
        if (unzGetCurrentFileInfo(archive, &fileInfo, nullptr, 0, nullptr, 0, nullptr, 0) != UNZ_OK ||
            !ReadEntryName(archive, fileInfo, entryName)) {
            MMS_LOGE("Failed to get file info inside zip");
            result = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }

        // Reject symbolic links to prevent a malicious package from planting links.
        if (IsSymlinkEntry(fileInfo, entryName)) {
            MMS_LOGE("Symbolic link entry is not allowed: %{public}s", entryName.c_str());
            result = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }

        std::string canonicalFullPath = FileUtils::WeaklyCanonical(outputDir + "/" + entryName);
        if (canonicalFullPath.substr(0, canonicalOutputDir.size()) != canonicalOutputDir) {
            MMS_LOGE("Invalid file path, possible path traversal attack");
            result = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }

        if (IsDirectoryEntry(fileInfo, entryName)) {
            if (!FileUtils::CreateDirectory(canonicalFullPath, MODEL_FILE_DIR_PERMISSION)) {
                MMS_LOGE("Failed to create directory entry");
                result = static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
                break;
            }
            continue;
        }

        // Create parent directories for file entries that live in sub-directories.
        std::string parentPath = FileUtils::GetParentPath(canonicalFullPath);
        if (!parentPath.empty() && !FileUtils::IsExistPath(parentPath) &&
            !FileUtils::CreateDirectory(parentPath, MODEL_FILE_DIR_PERMISSION)) {
            MMS_LOGE("Failed to create parent directory");
            result = static_cast<int32_t>(MMSError::E_DIRECTORY_CREATE_FAILED);
            break;
        }

        int err = unzOpenCurrentFile(archive);
        if (err != UNZ_OK) {
            MMS_LOGE("Failed to open file inside zip, err:%{public}d", err);
            result = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }

        uint64_t entryWritten = 0;
        bool writeOk = WriteToFile(archive, canonicalFullPath, totalExtracted, modelSize, entryWritten);
        unzCloseCurrentFile(archive);
        if (!writeOk) {
            MMS_LOGE("Failed to write file");
            result = static_cast<int32_t>(MMSError::E_ZIP_FAULT);
            break;
        }
        totalExtracted += entryWritten;
    } while (unzGoToNextFile(archive) == UNZ_OK);

    unzClose(archive);
    return result;
}

bool MmsZipExtractor::WriteToFile(unzFile archive, const std::string &fullPath, uint64_t alreadyExtracted,
    uint64_t maxTotalSize, uint64_t &entryWritten)
{
    entryWritten = 0;
    std::string normalizeFullPath = FileUtils::WeaklyCanonical(fullPath);
    MMS_CHECK_RETURN_LOGE(FileUtils::IsValidPath(normalizeFullPath), false, "Path is invalid for write to file.");
    MMS_LOGI("Extracting file");

    // Write into a temporary file with restrictive permissions first, then publish it
    // atomically. This avoids exposing a half-written/world-writable model file.
    std::string tempPath = normalizeFullPath + TEMP_FILE_SUFFIX;
    std::ofstream outFile(tempPath, std::ios::binary | std::ios::out | std::ios::trunc);
    MMS_CHECK_RETURN_LOGE(outFile.is_open(), false, "Failed to open output file.");

    std::vector<char> buffer(BUFFER_SIZE);
    while (true) {
        int bytesRead = unzReadCurrentFile(archive, buffer.data(), buffer.size());
        if (bytesRead > 0) {
            if (static_cast<uint64_t>(bytesRead) > maxTotalSize ||
                entryWritten + static_cast<uint64_t>(bytesRead) > maxTotalSize ||
                alreadyExtracted + entryWritten + static_cast<uint64_t>(bytesRead) > maxTotalSize) {
                MMS_LOGE("Extracted content exceeds the allowed size, possible zip bomb");
                outFile.close();
                std::remove(tempPath.c_str());
                return false;
            }
            entryWritten += static_cast<uint64_t>(bytesRead);
            outFile.write(buffer.data(), bytesRead);
            if (!outFile) {
                MMS_LOGE("Error writing file");
                outFile.close();
                std::remove(tempPath.c_str());
                return false;
            }
        } else if (bytesRead == 0) {
            break;
        } else {
            MMS_LOGE("Error reading file");
            outFile.close();
            std::remove(tempPath.c_str());
            return false;
        }
    }
    outFile.close();

    // Content is fully written; fix permissions before publishing. Failure here aborts.
    if (!FileUtils::ChmodFileOrDir(tempPath, MODEL_FILE_PERMISSION)) {
        MMS_LOGE("Chmod temp file failed");
        std::remove(tempPath.c_str());
        return false;
    }
    if (std::rename(tempPath.c_str(), normalizeFullPath.c_str()) != 0) {
        MMS_LOGE("Publish extracted file failed");
        std::remove(tempPath.c_str());
        return false;
    }
    return true;
}
}  // namespace ModelManagerService
}  // namespace OHOS
