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

#ifndef MODEL_AUTH_MANAGER_MOCK_H
#define MODEL_AUTH_MANAGER_MOCK_H

#include <gmock/gmock.h>
#include <string>

#include "model_auth_manager.h"

namespace OHOS {
namespace ModelManagerService {

class ModelAuthManagerMock {
public:
    static ModelAuthManagerMock *GetInstance()
    {
        static ModelAuthManagerMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, RequestAuthViaDialog,
        (const ModelDownloadInfo &info, int32_t callerPid, uint64_t modelSize, uint32_t callerTokenId), ());
    MOCK_METHOD(int32_t, HandleAuthResult,
        (const std::string &reqKey, int32_t authResult), ());
    MOCK_METHOD(bool, IsAuthorized, (const std::string &modelName, int32_t userId), (const));
    MOCK_METHOD(bool, GrantAuthorization, (const std::string &modelName, int32_t userId), ());
    MOCK_METHOD(int32_t, RemoveAuthFile, (const std::string &modelName, int32_t userId), ());

    static ModelAuthManagerMock *GetMock() { return GetInstance(); }

private:
    ModelAuthManagerMock() = default;
    ~ModelAuthManagerMock() = default;
    ModelAuthManagerMock(const ModelAuthManagerMock &) = delete;
    ModelAuthManagerMock &operator=(const ModelAuthManagerMock &) = delete;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MODEL_AUTH_MANAGER_MOCK_H
