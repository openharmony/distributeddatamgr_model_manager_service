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

// Shared IPC wire definitions for the lite (liteos_a) model manager.
// Mirrors the subset of the L2 IDL surface that covers cloud download/update.

#ifndef MMS_LITE_IPC_CODE_H
#define MMS_LITE_IPC_CODE_H

#include <cstdint>

namespace OHOS {
namespace ModelManagerService {

// samgr_lite service/feature name registered by the lite server.
constexpr const char *MMS_LITE_SERVICE_NAME = "dcas_model_manager";

// Command codes (must stay stable for client/server compatibility).
enum MmsIpcCode : uint32_t {
    MMS_IPC_FIRST = 1,
    MMS_IPC_CHECK_UPDATE = 1,
    MMS_IPC_REGISTER_STATUS_CALLBACK,
    MMS_IPC_UNREGISTER_STATUS_CALLBACK,
    MMS_IPC_GET_INSTALL_INFO,
    MMS_IPC_DOWNLOAD,
    MMS_IPC_PAUSE,
    MMS_IPC_RESUME,
    MMS_IPC_CANCEL,
    // Server -> client status push (invoked on the client-registered SvcIdentity)
    MMS_IPC_STATUS_CHANGED,
    MMS_IPC_LAST,
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_IPC_CODE_H
