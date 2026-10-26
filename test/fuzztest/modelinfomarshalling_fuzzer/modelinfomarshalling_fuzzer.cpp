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

#include "modelinfomarshalling_fuzzer.h"

#include <cstdint>
#include <string>
#include "fuzzer/FuzzedDataProvider.h"
#include "model_download_info.h"
#include "parcel.h"

using namespace OHOS::ModelManagerService;

namespace OHOS {

void ModelInfoMarshallingFuzz(FuzzedDataProvider &provider)
{
    std::string name = provider.ConsumeRandomLengthString();
    std::string path = provider.ConsumeRandomLengthString();
    std::string version = provider.ConsumeRandomLengthString();
    int32_t statusInt = provider.ConsumeIntegralInRange<int32_t>(0, 10);
    ModelStatus status = static_cast<ModelStatus>(statusInt);
    bool isEnable = provider.ConsumeBool();
    uint8_t progress = provider.ConsumeIntegral<uint8_t>();

    ModelDownloadInfo modelInfoIn(name, path, version, status, isEnable, progress);

    Parcel parcel;
    bool marshallingResult = modelInfoIn.Marshalling(parcel);

    if (marshallingResult) {
        ModelDownloadInfo *modelInfoOut = ModelDownloadInfo::Unmarshalling(parcel);
        if (modelInfoOut != nullptr) {
            delete modelInfoOut;
        }
    }
}

}  // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    FuzzedDataProvider provider(data, size);
    OHOS::ModelInfoMarshallingFuzz(provider);
    return 0;
}
