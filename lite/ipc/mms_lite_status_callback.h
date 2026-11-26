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

#ifndef MMS_LITE_STATUS_CALLBACK_H
#define MMS_LITE_STATUS_CALLBACK_H

#include <map>
#include <mutex>
#include <string>

#include "iunknown.h"
#include "serializer.h"

#include "imodel_status_callback.h"
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

// Bridges business status notifications back to lite IPC clients. Each client
// registers its SvcIdentity under a model name; on a status change the server
// sends MMS_IPC_STATUS_CHANGED to all identities registered for that model.
class MmsLiteCallbackRegistry {
public:
    static MmsLiteCallbackRegistry &GetInstance();

    void Add(const std::string &modelName, const SvcIdentity &svc);
    void Remove(const std::string &modelName);
    void RemoveBySvc(const SvcIdentity &svc);
    void Notify(int32_t error, const ModelDownloadInfo &info);

private:
    MmsLiteCallbackRegistry() = default;
    std::mutex mutex_;
    std::multimap<std::string, SvcIdentity> clients_;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_STATUS_CALLBACK_H
