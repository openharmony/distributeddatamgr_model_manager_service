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

#include "mmsclientdownloadbyauth_fuzzer.h"

#include <cstdint>
#include <string>
#include "fuzzer/FuzzedDataProvider.h"
#include "mms_client.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

namespace OHOS {

void MmsClientDownloadByAuthFuzz(FuzzedDataProvider &provider)
{
    std::string name = provider.ConsumeRandomLengthString();
    std::string path = provider.ConsumeRandomLengthString();
    std::string version = provider.ConsumeRandomLengthString();
    // ModelStatus has values 0..COMPILE_FAILED; keep the cast in-range.
    ModelStatus status = static_cast<ModelStatus>(provider.ConsumeIntegralInRange<uint8_t>(
        0, static_cast<uint8_t>(ModelStatus::COMPILE_FAILED)));
    bool isEnable = provider.ConsumeBool();
    uint8_t progress = provider.ConsumeIntegral<uint8_t>();

    ModelDownloadInfo modelInfo(name, path, version, status, isEnable, progress);
    DownloadAuthResult authResult = static_cast<DownloadAuthResult>(provider.ConsumeIntegralInRange<int32_t>(
        0, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN)));

    MMSClient &client = MMSClient::GetInstance();
    client.DownloadByAuth(modelInfo, authResult);
}

}  // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    FuzzedDataProvider provider(data, size);
    OHOS::MmsClientDownloadByAuthFuzz(provider);
    return 0;
}
