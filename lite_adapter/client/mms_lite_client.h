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

#ifndef MMS_LITE_CLIENT_H
#define MMS_LITE_CLIENT_H

#include <cstdint>
#include <functional>
#include <mutex>

#include "serializer.h"

#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

// Thin synchronous ipc_single client used by the MMSClient implementation.
class MmsLiteIpcClient {
public:
    static MmsLiteIpcClient &GetInstance();

    // Performs a synchronous Invoke. The request builder writes into req; the
    // reply IpcIo is returned for the caller to parse.
    int32_t Invoke(uint32_t code, const SvcIdentity *callbackSvc,
                   const std::function<void(IpcIo *)> &buildReq, IpcIo *reply);

    // Local SvcIdentity handed to the server so it can push status changes.
    const SvcIdentity &GetCallbackSvc();

private:
    MmsLiteIpcClient();
    bool EnsureStubReady();

    std::mutex mutex_;
    bool ready_ = false;
    SvcIdentity callbackSvc_{};
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_CLIENT_H
