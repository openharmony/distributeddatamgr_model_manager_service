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

// CA bundle query of the default download adapter on the standard system.
// It is a file of its own because the small system replaces it with
// lite_adapter/port/http_download_adapter_lite.cpp.

#include <string>

#include "http_download_adapter.h"

namespace OHOS {
namespace ModelManagerService {

// The libcurl of the standard system verifies the server against the
// certificate store built into it, so no bundle is named there.
std::string HttpDownloadAdapter::GetCaBundlePath()
{
    return "";
}

}  // namespace ModelManagerService
}  // namespace OHOS
