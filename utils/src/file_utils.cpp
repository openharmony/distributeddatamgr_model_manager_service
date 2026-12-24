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

#include "file_utils.h"

#include <fstream>
#include <regex>
#include <sys/stat.h>
#include <system_error>
#include <string>
#include <sys/statvfs.h>
#include <unistd.h>
#include "common.h"
#include "mms_logger.h"
#include "mms_error_code.h"

constexpr int64_t MODEL_SIZE_BUFFER_FACTOR = 2; // downloaded size must not exceed 2x model size + reserved buffer

namespace OHOS {
namespace ModelManagerService {

namespace fs = std::filesystem;

const std::vector<std::string> PATH_WHITE_VECTOR = {MMS_SERVICE_BOX_PATH};
constexpr uint64_t ONE_MB_SIZE = 1024 * 1024;

std::string FileUtils::VerifyPath(const std::string &path)
{
    if (path.empty()) {
        MMS_LOGW("the path is empty");
        return "";
    }
    char buf[PATH_MAX] = {0};
    if (realpath(path.c_str(), buf) == nullptr) {
        MMS_LOGW("get realpath fail!");
        return "";
    }
    std::string normalizedPath = buf;
    return normalizedPath;
}

bool FileUtils::IsExistPath(const std::string &path)
{
    std::string normalizedPath = VerifyPath(path);
    if (normalizedPath.empty()) {
        MMS_LOGW("Path not exist");
        return false;
    }
    return true;
}

std::string FileUtils::WeaklyCanonical(const std::string &path)
{
    if (path.empty()) {
        MMS_LOGW("the path is empty");
        return "";
    }

    std::error_code ec;
    fs::path canonicalPath = fs::weakly_canonical(fs::path(path), ec);
    if (ec) {
        MMS_LOGW("path normalize failed %{public}s", ec.message().c_str());
        return "";
    }

    return canonicalPath.make_preferred().string();
}

std::string FileUtils::ValidRealPath(const std::string &path)
{
    if (path.empty()) {
        MMS_LOGW("Empty file path provided");
        return "";
    }

    if (path.find('\0') != std::string::npos) {
        MMS_LOGW("File path contains null character '\\0', invalid");
        return "";
    }

    char realPath[PATH_MAX] = {};
    if (realpath(path.c_str(), realPath) == nullptr) {
        MMS_LOGW("Failed to resolve real path");
        return "";
    }

    MMS_LOGD("Successfully validated file path");
    return std::string(realPath);
}

bool FileUtils::IsValidPath(const std::string &path)
{
    if (path.empty()) {
        MMS_LOGW("the path is empty");
        return false;
    }

    static const std::regex pathTraversalPattern(R"((\.\/|\.\.\/|\.\\\.\\))", std::regex::icase);
    if (std::regex_search(path, pathTraversalPattern) || path.find('*') != std::string::npos ||
        path.find('\0') != std::string::npos || path.find("//") != std::string::npos) {
        MMS_LOGE("file path can't contain ./、../、.\\.\\、*、\\0、// !");
        return false;
    }
    if (
        // Verify the last 2 characters
        (path.size() >= 2 && path.substr(path.size() - 2) == "/.") ||
        // Verify the last 3 characters
        (path.size() >= 3 && path.substr(path.size() - 3) == "/..")) {
        MMS_LOGE("file path can't endswith /. or //.. !");
        return false;
    }

    if (!IsPathInWhitelist(path)) {
        MMS_LOGE("File path is not in white list");
        return false;
    }
    return true;
}

bool FileUtils::IsDirectory(const std::string &path)
{
    std::string normalizedPath = VerifyPath(path);
    if (normalizedPath.empty()) {
        MMS_LOGE("Path is invalid for check directory.");
        return false;
    }
    std::error_code ec;
    bool isDir = fs::is_directory(normalizedPath, ec);
    if (ec) {
        MMS_LOGE("Check dir error %{public}s", ec.message().c_str());
        return false;
    }
    if (!isDir) {
        MMS_LOGE("It is not dir.");
        return false;
    }
    return true;
}

bool FileUtils::CreateDirectory(const std::string &path, const mode_t mode)
{
    std::string normalizedPath = WeaklyCanonical(path);
    if (!IsPathInWhitelist(normalizedPath)) {
        MMS_LOGE("Path is not in white list");
        return false;
    }

    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Invalid path");
        return false;
    }

    if (IsExistPath(normalizedPath)) {
        if (IsDirectory(normalizedPath)) {
            MMS_LOGI("Directory already exists.");
            return true;
        }
        MMS_LOGE("Path exists but is not a directory.");
        return false;
    }
 
    size_t pos = 0;
    std::string token;
    if (normalizedPath[static_cast<size_t>(normalizedPath.size()) - 1] != '/') {
        normalizedPath += "/";
    }

    while ((pos = normalizedPath.find_first_of('/', pos)) != std::string::npos) {
        token = normalizedPath.substr(0, pos++);
        if (token.empty()) {
            continue;
        }
        if (mkdir(token.c_str(), mode) != 0 && errno != EEXIST) {
            MMS_LOGE("Failed to create directory, errno: %{public}d", errno);
            return false;
        }
    }
    return true;
}

bool FileUtils::IsValidFileName(const std::string &fileName)
{
    if (fileName.empty()) {
        return false;
    }

    if (fileName.find('/') != std::string::npos) {
        return false;
    }

    if (fileName.find('\\') != std::string::npos) {
        return false;
    }

    if (fileName.find("..") != std::string::npos) {
        return false;
    }

    return true;
}

bool FileUtils::IsPathInWhitelist(const std::string &path)
{
    for (const auto &prefix : PATH_WHITE_VECTOR) {
        if (path.compare(0, prefix.size(), prefix) == 0) {
            return true;
        }
    }
    return false;
}

bool FileUtils::CopyFile(const std::string &srcPath, const std::string &dstPath, const std::string &dstFileName)
{
    std::string canonicalSrcPath = VerifyPath(srcPath);
    std::string canonicalDstPath = VerifyPath(dstPath);
    if (canonicalSrcPath.empty() || canonicalDstPath.empty()) {
        MMS_LOGE("Invalid src or dst path");
        return false;
    }
    std::string targetPath = NormalizePath(canonicalDstPath + "/");
    if (!IsValidFileName(dstFileName) || !IsPathInWhitelist(targetPath)) {
        MMS_LOGE("Invalid file name or path");
        return false;
    }

    std::ifstream srcFile(canonicalSrcPath, std::ios::binary);
    if (!srcFile.is_open()) {
        MMS_LOGE("Failed to open source file");
        return false;
    }

    std::ofstream dstFile(targetPath + dstFileName, std::ios::binary | std::ios::trunc);
    if (!dstFile.is_open()) {
        MMS_LOGE("Failed to open write file");
        return false;
    }
    dstFile << srcFile.rdbuf();
    if (!dstFile) {
        MMS_LOGE("Failed to write buffer to file");
        return false;
    }

    dstFile.flush();
    if (dstFile.fail()) {
        MMS_LOGE("Flush failed after writing to file");
        return false;
    }

    return true;
}

bool FileUtils::DeleteFile(const std::string &filePath)
{
    std::string normalPath = VerifyPath(filePath);
    if (normalPath.empty()) {
        MMS_LOGW("file not exist");
        return false;
    }
    if (!IsPathInWhitelist(normalPath)) {
        MMS_LOGE("File path is not in white list");
        return false;
    }
    if (std::filesystem::is_directory(normalPath)) {
        MMS_LOGE("Attempted to delete directory instead of file");
        return false;
    }
    std::error_code ec;
    bool result = std::filesystem::remove(normalPath, ec);
    MMS_CHECK_RETURN_LOGE(!ec && result, false, "Failed to delete file");
    return true;
}

bool FileUtils::DeleteDir(const std::string &dirPath)
{
    std::string normalPath = VerifyPath(dirPath);
    if (normalPath.empty()) {
        MMS_LOGW("file not exist");
        return false;
    }
    std::error_code ec;
    if (std::filesystem::is_regular_file(normalPath, ec)) {
        MMS_LOGE("Attempted to delete file instead of dir");
        return false;
    }
    MMS_CHECK_RETURN_LOGE(!ec, false, "Check path failed");
    auto count = std::filesystem::remove_all(normalPath, ec);
    MMS_CHECK_RETURN_LOGE(!ec, false, "Failed to delete dir");
    MMS_CHECK_RETURN_LOGE(count != 0, false, "Failed to delete dir: path may not exist or is empty");
    return true;
}

std::string FileUtils::ForceCanonical(const std::string &path)
{
    if (path.empty()) {
        MMS_LOGW("the path is empty");
        return "";
    }
    char buf[PATH_MAX] = {0};
    if (realpath(path.c_str(), buf) == nullptr) {
        MMS_LOGW("get realpath fail!");
        return "";
    }
    std::string normalizedPath = buf;
    struct stat buffer;
    if (stat(normalizedPath.c_str(), &buffer) != 0) {
        MMS_LOGW("stat path stat failed");
        return "";
    }
    return normalizedPath;
}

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

int32_t FileUtils::CheckModelDownloadFile(const std::string &downloadPath, uint64_t &size)
{
    size = 0;
    if (!FileUtils::IsExistPath(downloadPath)) {
        MMS_LOGD("DownloadPath is not exist");
        return static_cast<int32_t>(MMSError::E_MODEL_NOT_FOUND);
    }

    size = FileUtils::GetFileSize(downloadPath);
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t FileUtils::CheckAvailDiskSpace(const std::string &path, uint64_t requiredSize)
{
    if (requiredSize == 0) {
        MMS_LOGE("Required space is invalid.");
        return static_cast<int32_t>(MMSError::E_NO_DISK_SPACE);
    }
    struct statvfs fsInfo;
    std::string parentDir = GetParentPath(path);
    if (parentDir.empty()) {
        MMS_LOGW("No parent directory found.");
        // Do not block downloading, just return OK
        return static_cast<int32_t>(MMSError::E_OK);
    }

    if (statvfs(parentDir.c_str(), &fsInfo) < 0) {
        MMS_LOGW("Failed to get disk space information %{public}s.", strerror(errno));
        return static_cast<int32_t>(MMSError::E_NO_DISK_SPACE);
    }

    unsigned long block_size = fsInfo.f_bsize;
    unsigned long available_blocks = fsInfo.f_bavail;
    uint64_t availableSpace = static_cast<uint64_t>(block_size) * available_blocks;

    MMS_LOGI("Available space: %{public}llu MB\n", static_cast<unsigned long long>(availableSpace / (ONE_MB_SIZE)));
    if (availableSpace < requiredSize) {
        MMS_LOGW("requiredSize: %{public}llu MB, availableSpace: %{public}llu MB\n",
            static_cast<unsigned long long>(requiredSize / (ONE_MB_SIZE)),
            static_cast<unsigned long long>(availableSpace / (ONE_MB_SIZE)));
        return static_cast<int32_t>(MMSError::E_NO_DISK_SPACE);
    }

    return static_cast<int32_t>(MMSError::E_OK);
}

std::string FileUtils::GetParentPath(const std::string &path)
{
    std::string normalizedPath = WeaklyCanonical(path);
    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Path is invalid for get parent path.");
        return "";
    }
    fs::path fsPath(normalizedPath);
    std::string parentDir = fsPath.parent_path().string();
    return parentDir;
}

bool FileUtils::ChmodFileOrDir(const std::string &path, const mode_t mode)
{
    std::string normalizedPath = ForceCanonical(path);
    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Path is invalid for chmod.");
        return false;
    }
    if (!IsExistPath(normalizedPath)) {
        MMS_LOGE("File is not exist!");
        return false;
    }
    if (chmod(normalizedPath.c_str(), mode) == 0) {
        return true;
    }
    MMS_LOGE("chmod file fail: %{public}s", strerror(errno));
    return false;
}

uint64_t FileUtils::GetFileSize(const std::string &path)
{
    std::string normalizedPath = ForceCanonical(path);
    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Path is invalid for get file size.");
        return 0;
    }
    struct stat st;
    if (stat(normalizedPath.c_str(), &st) != 0) {
        MMS_LOGE("GetFileSize is Failed %{public}d", errno);
        return 0;
    }
    if (!S_ISREG(st.st_mode)) {
        MMS_LOGE("Path is not a regular file.");
        return 0;
    }
    return st.st_size;
}

uint64_t FileUtils::GetModelDirSize(const std::string &dirPath)
{
    std::string normalizedPath = ForceCanonical(dirPath);
    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Path is invalid for get model dir size.");
        return 0;
    }
    std::error_code ec;
    fs::directory_entry entry(normalizedPath);
    if (!entry.is_directory(ec) || ec) {
        MMS_LOGW("Model dir is not a directory: %{public}s", normalizedPath.c_str());
        return 0;
    }
    uint64_t totalSize = 0;
    for (auto it = fs::recursive_directory_iterator(normalizedPath,
             fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) {
            MMS_LOGW("Iterate model dir failed: %{public}s", ec.message().c_str());
            ec.clear();
            continue;
        }
        std::error_code symlinkEc;
        auto status = it->symlink_status(symlinkEc);
        if (symlinkEc || !fs::is_regular_file(status)) {
            continue;
        }
        std::string fileName = it->path().filename().string();
        if (!fileName.empty() && fileName.front() == '.') {
            continue;
        }
        std::string extension = it->path().extension().string();
        if (extension == ".xml" || extension == ".json" || extension == ".tmp" || extension == ".zip") {
            continue;
        }
        std::error_code statEc;
        auto fileSize = it->file_size(statEc);
        if (statEc) {
            MMS_LOGW("Get file size failed: %{public}s", it->path().string().c_str());
            continue;
        }
        totalSize += fileSize;
    }
    return totalSize;
}

bool FileUtils::ChownFileOrDir(const std::string &path, const uid_t newUid, const gid_t newGid)
{
    std::string normalizedPath = ForceCanonical(path);
    if (!IsValidPath(normalizedPath)) {
        MMS_LOGE("Path is invalid for chown.");
        return false;
    }
    if (!IsExistPath(normalizedPath)) {
        MMS_LOGE("File is not exist!");
        return false;
    }
    if (chown(normalizedPath.c_str(), newUid, newGid) == 0) {
        return true;
    }
    MMS_LOGE("Chown file fail!");
    return false;
}

std::string FileUtils::NormalizePath(const std::string &path)
{
    std::filesystem::path normalPath(path);
    return normalPath.lexically_normal().string();
}

bool FileUtils::PathToRealPath(const std::string &filePath, std::string &fileRealPath)
{
    if (filePath.empty()) {
        MMS_LOGE("filePathDir is empty!");
        return false;
    }

    if (filePath.length() >= PATH_MAX) {
        MMS_LOGE("path len is error, the len is: [%{public}zu]", filePath.length());
        return false;
    }

    char tmpPathDir[PATH_MAX] = {0};
    if (realpath(filePath.c_str(), tmpPathDir) == nullptr) {
        MMS_LOGE("get realpath fail!");
        return false;
    }

    fileRealPath = tmpPathDir;
    if ((fileRealPath.length() >= PATH_MAX)) {
        MMS_LOGE("real path len too long, the len is: [%{public}zu]", fileRealPath.length());
        return false;
    }

    return true;
}
}  // namespace ModelManagerService
}  // namespace OHOS
