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

#include "model_lock_guard.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <new>

#include "mms_logger.h"
#include "model_dir_lock_protocol.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
// 锁文件名与权限来自共享协议头 model_dir_lock_protocol.h（本仓库与运行态仓库共用），
// 不得在本仓库单独修改
constexpr const char *LOCK_FILE_NAME = MODEL_DIR_LOCK_FILE_NAME;
constexpr mode_t LOCK_FILE_PERMISSION = MODEL_DIR_LOCK_FILE_PERMISSION;
}  // namespace

int32_t ModelLockGuard::CreateLockFile(const std::string &modelDir)
{
    if (modelDir.empty()) {
        MMS_LOGE("Model dir is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::string lockFilePath = modelDir;
    if (lockFilePath.back() != '/') {
        lockFilePath += '/';
    }
    lockFilePath += LOCK_FILE_NAME;
    // O_CREAT | O_EXCL: create only when absent so a file another process is
    // holding is never truncated or replaced; EEXIST means already present.
    int lockFd = TEMP_FAILURE_RETRY(open(lockFilePath.c_str(), O_CREAT | O_EXCL | O_WRONLY, LOCK_FILE_PERMISSION));
    if (lockFd >= 0) {
        close(lockFd);
        MMS_LOGI("Model lock file created");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (errno == EEXIST) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGE("Create lock file failed, errno=%{public}d", errno);
    return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
}

int32_t ModelLockGuard::LockModelDir(int lockOperation, ModelLockGuard *&guard, const std::string &lockFilePath)
{
    int lockFd = TEMP_FAILURE_RETRY(open(lockFilePath.c_str(), O_CREAT | O_RDWR, LOCK_FILE_PERMISSION));
    if (lockFd < 0) {
        MMS_LOGE("Open lock file failed, errno=%{public}d", errno);
        return static_cast<int32_t>(MMSError::MANAGE_E_FILE_OPEN_FAILED);
    }
    int ret = TEMP_FAILURE_RETRY(flock(lockFd, lockOperation | LOCK_NB));
    if (ret != 0) {
        MMS_LOGW("Lock file is busy or lock failed, errno=%{public}d", errno);
        close(lockFd);
        return static_cast<int32_t>(MMSError::MANAGE_E_BUSY);
    }
    guard = new (std::nothrow) ModelLockGuard(lockFilePath, lockFd);
    if (guard == nullptr) {
        MMS_LOGE("Alloc ModelLockGuard failed.");
        close(lockFd);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelLockGuard::TryLock(const std::string &modelDir, ModelLockGuard *&guard)
{
    guard = nullptr;
    if (modelDir.empty()) {
        MMS_LOGE("Model dir is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::string lockFilePath = modelDir;
    if (lockFilePath.back() != '/') {
        lockFilePath += '/';
    }
    lockFilePath += LOCK_FILE_NAME;
    return LockModelDir(LOCK_EX, guard, lockFilePath);
}

int32_t ModelLockGuard::TryLockShared(const std::string &modelDir, ModelLockGuard *&guard)
{
    guard = nullptr;
    if (modelDir.empty()) {
        MMS_LOGE("Model dir is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    std::string lockFilePath = modelDir;
    if (lockFilePath.back() != '/') {
        lockFilePath += '/';
    }
    lockFilePath += LOCK_FILE_NAME;
    return LockModelDir(LOCK_SH, guard, lockFilePath);
}

ModelLockGuard::ModelLockGuard(const std::string &lockFilePath, int lockFd)
    : lockFilePath_(lockFilePath), lockFd_(lockFd)
{
    MMS_LOGI("Model lock acquired");
}

ModelLockGuard::~ModelLockGuard()
{
    if (lockFd_ >= 0) {
        flock(lockFd_, LOCK_UN);
        close(lockFd_);
        lockFd_ = -1;
        MMS_LOGI("Model lock released");
    }
}

}  // namespace ModelManagerService
}  // namespace OHOS
