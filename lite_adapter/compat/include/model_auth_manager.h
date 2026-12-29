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

// Lite (liteos_a) replacement for the standard ModelAuthManager. The small
// system has no ability/auth dialog; HTTPS downloads proceed directly. The
// methods used by the business core are provided as permissive stubs.

#ifndef MMS_LITE_MODEL_AUTH_MANAGER_H
#define MMS_LITE_MODEL_AUTH_MANAGER_H

#include <cstdint>
#include <string>

#include "common.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

class ModelAuthManager {
public:
    static ModelAuthManager &GetInstance();
    ~ModelAuthManager() = default;

    static bool IsMmsDialogHap();
    static std::string MakeAuthKey(const std::string &modelName, int32_t userId);

    int32_t RequestAuthViaDialog(const ModelDownloadInfo &info, int32_t callerPid, uint64_t modelSize,
                                 uint32_t callerTokenId);
    int32_t HandleAuthResult(const std::string &reqKey, int32_t authResult);
    int32_t AbortAuthRequest(const std::string &reqKey, int32_t errCode);
    int32_t HandleDialogDisconnected(const std::string &reqKey);
    bool IsAuthorized(const std::string &modelName, int32_t userId);
    int32_t RemoveAuthFile(const std::string &modelName, int32_t userId);
    void RemoveAllAuthFiles(const std::string &modelName);
    bool HasPendingAuthRequest();
    // The small system never shows an authorization dialog, so no download is
    // ever deferred; the call only keeps the business core linkable.
    void RemoveDeferredDownload(const std::string &modelName);
    // No download is ever deferred on the small system, see above.
    bool HasDeferredDownload();

private:
    ModelAuthManager() = default;
    ModelAuthManager(const ModelAuthManager &) = delete;
    ModelAuthManager &operator=(const ModelAuthManager &) = delete;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_MODEL_AUTH_MANAGER_H
