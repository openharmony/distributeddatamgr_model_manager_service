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

#include "mms_lite_status_callback.h"

#include "ipc_skeleton.h"

#include "mms_codec.h"
#include "mms_ipc_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
constexpr size_t MMS_IPC_BUFFER_SIZE = 8 * 1024;
constexpr size_t MMS_IPC_OBJ_NUM = 8;

bool SameSvc(const SvcIdentity &a, const SvcIdentity &b)
{
    return a.handle == b.handle && a.token == b.token && a.cookie == b.cookie;
}
} // namespace

MmsLiteCallbackRegistry &MmsLiteCallbackRegistry::GetInstance()
{
    static MmsLiteCallbackRegistry instance;
    return instance;
}

void MmsLiteCallbackRegistry::Add(const std::string &modelName, const SvcIdentity &svc)
{
    std::lock_guard<std::mutex> lock(mutex_);
    clients_.emplace(modelName, svc);
}

void MmsLiteCallbackRegistry::Remove(const std::string &modelName)
{
    std::lock_guard<std::mutex> lock(mutex_);
    clients_.erase(modelName);
}

void MmsLiteCallbackRegistry::RemoveBySvc(const SvcIdentity &svc)
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = clients_.begin(); it != clients_.end();) {
        if (SameSvc(it->second, svc)) {
            it = clients_.erase(it);
        } else {
            ++it;
        }
    }
}

void MmsLiteCallbackRegistry::Notify(int32_t error, const ModelDownloadInfo &info)
{
    std::vector<SvcIdentity> targets;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto range = clients_.equal_range(info.GetName());
        for (auto it = range.first; it != range.second; ++it) {
            targets.push_back(it->second);
        }
    }
    for (const auto &svc : targets) {
        uint8_t data[MMS_IPC_BUFFER_SIZE] = {0};
        IpcIo io;
        IpcIoInit(&io, data, sizeof(data), MMS_IPC_OBJ_NUM);
        WriteInt32(&io, error);
        MmsWriteInfo(&io, info);

        uint8_t replyBuf[64] = {0};
        IpcIo reply;
        IpcIoInit(&reply, replyBuf, sizeof(replyBuf), 0);
        MessageOption option;
        MessageOptionInit(&option);
        int32_t rc = SendRequest(svc, MMS_IPC_STATUS_CHANGED, &io, &reply, option, nullptr);
        if (rc != 0) {
            MMS_LOGE("Push status to client failed rc=%{public}d", rc);
        }
    }
}

} // namespace ModelManagerService
} // namespace OHOS
