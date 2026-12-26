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

#ifndef MMS_MODEL_LOCK_GUARD_H
#define MMS_MODEL_LOCK_GUARD_H

#include <string>
#include "mms_error_code.h"

namespace OHOS {
namespace ModelManagerService {

// Non-blocking exclusive lock guarding model directory deletion against
// concurrent downloads/installs. The lock is a "<modelDir>/.lock" file held via
// flock(LOCK_EX | LOCK_NB); TryLock fails with MANAGE_E_BUSY when another
// process holds it. The lock is released automatically on destruction
// (including process death, which the kernel handles by closing the fd).
class ModelLockGuard {
public:
    // Attempts to open and lock <modelDir>/.lock without blocking.
    static int32_t TryLock(const std::string &modelDir, ModelLockGuard *&guard);

    // Attempts to take a non-blocking shared lock (flock LOCK_SH | LOCK_NB) on
    // <modelDir>/.lock. Used by the external runtime adapter to keep a model
    // directory alive while the model is loaded or running, so cleanup cannot
    // acquire the exclusive lock and delete it.
    static int32_t TryLockShared(const std::string &modelDir, ModelLockGuard *&guard);

    // Creates an empty <modelDir>/.lock when absent (idempotent, never
    // truncates an existing file). Used by the install path so the lock file
    // exists alongside the model files, and by the SA-startup backfill scan.
    static int32_t CreateLockFile(const std::string &modelDir);

    ~ModelLockGuard();
    ModelLockGuard(const ModelLockGuard &) = delete;
    ModelLockGuard &operator=(const ModelLockGuard &) = delete;
    ModelLockGuard(ModelLockGuard &&) = delete;
    ModelLockGuard &operator=(ModelLockGuard &&) = delete;

private:
    ModelLockGuard(const std::string &lockFilePath, int lockFd);

    // Opens <lockFilePath> and takes a non-blocking flock; on success allocates
    // the guard (calls the private constructor above).
    static int32_t LockModelDir(int lockOperation, ModelLockGuard *&guard, const std::string &lockFilePath);

    std::string lockFilePath_;
    int lockFd_ = -1;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_MODEL_LOCK_GUARD_H
