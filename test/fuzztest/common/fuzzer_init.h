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

#ifndef OHOS_MMS_FUZZTEST_COMMON_FUZZER_INIT_H
#define OHOS_MMS_FUZZTEST_COMMON_FUZZER_INIT_H

#include <string>
#include "model_download_info.h"

namespace OHOS {
namespace ModelManagerService {

class MmsFuzzerInit {
public:
    MmsFuzzerInit() {}
    ~MmsFuzzerInit() {}

    ModelDownloadInfo CreateModelInfo(const std::string &name, const std::string &path,
                              const std::string &version, ModelStatus status,
                              bool isEnable, uint8_t progress);
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // OHOS_MMS_FUZZTEST_COMMON_FUZZER_INIT_H
