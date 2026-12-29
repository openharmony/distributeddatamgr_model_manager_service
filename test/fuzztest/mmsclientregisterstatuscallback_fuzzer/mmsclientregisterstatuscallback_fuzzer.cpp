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

#include "mmsclientregisterstatuscallback_fuzzer.h"

#include <cstdint>
#include <string>
#include "fuzzer/FuzzedDataProvider.h"
#include "mms_client.h"
#include "mms_model_status_callback.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

namespace OHOS {

void MmsClientRegisterStatusCallbackFuzz(FuzzedDataProvider &provider)
{
    std::string name = provider.ConsumeRandomLengthString();
    bool useNullCallback = provider.ConsumeBool();

    ModelDownloadInfo modelInfo(name);

    MMSClient &client = MMSClient::GetInstance();
    if (useNullCallback) {
        sptr<IModelStatusCallback> nullCallback;
        client.RegisterStatusCallback(modelInfo, nullCallback);
        return;
    }

    sptr<IModelStatusCallback> statusCallback = sptr<MmsModelStatusCallback>::MakeSptr();
    client.RegisterStatusCallback(modelInfo, statusCallback);
    // Unregister with the same name to keep the singleton callback map bounded
    // across fuzz iterations.
    client.UnregisterStatusCallback(modelInfo);
}

}  // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    FuzzedDataProvider provider(data, size);
    OHOS::MmsClientRegisterStatusCallbackFuzz(provider);
    return 0;
}
