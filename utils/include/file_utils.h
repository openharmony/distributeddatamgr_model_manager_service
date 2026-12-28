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

#ifndef MMS_FILE_UTILS_H
#define MMS_FILE_UTILS_H

#include <string>
#include <sys/stat.h>

namespace OHOS {
namespace ModelManagerService {
class FileUtils {
public:
    static bool IsExistPath(const std::string &path);
    static bool CreateDirectory(const std::string& path, const mode_t mode);
    static bool CopyFile(const std::string &srcPath, const std::string &dstPath,
                  const std::string &dstFileName);
    static bool DeleteFile(const std::string &filePath);

    static std::string ForceCanonical(const std::string &path);
    static std::string WeaklyCanonical(const std::string &path);
    static bool IsValidPath(const std::string &path);
    static std::string ValidRealPath(const std::string &path);
    static bool IsDirectory(const std::string& path);
    static bool ChownFileOrDir(const std::string& path, const uid_t newUid, const gid_t newGid);

    // Free space a package needs before it is extracted; 0 means the need cannot be computed and
    // the package is refused. The rule is defined per platform: the standard system keeps its
    // fixed rule (utils/src/file_utils_disk_space.cpp), the small system derives the need from
    // the content of the package (lite_adapter/port/file_utils_disk_space_lite.cpp).
    static uint64_t GetRequiredDiskSpace(const std::string &downloadPath, uint64_t modelSize);
    static int32_t CheckAvailDiskSpace(const std::string &path, uint64_t requiredSize);
    static std::string GetParentPath(const std::string &path);
    static bool ChmodFileOrDir(const std::string &path, const mode_t mode);
    static int32_t CheckModelDownloadFile(const std::string &downloadPath, uint64_t &size);
    static uint64_t GetFileSize(const std::string &path);
    static bool DeleteDir(const std::string &dirPath);
    static std::string NormalizePath(const std::string& path);
    static bool PathToRealPath(const std::string &filePath, std::string& fileRealPath);
    static bool IsValidFileName(const std::string &fileName);

private:
    FileUtils() = delete;
    ~FileUtils() = delete;
    static std::string VerifyPath(const std::string &path);
    static bool IsPathInWhitelist(const std::string &path);
};
}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_FILE_UTILS_H