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

// Lite part of the default download adapter; the rest of the adapter is the
// source shared with the standard system. The libcurl of the small system
// (mbedTLS backend) is built without a default CA bundle and the small system
// has no certificate manager, so HTTPS needs the bundle this component installs
// into the image (copy target mms_lite_ca_bundle).

#include <unistd.h>

#include <string>

#include "http_download_adapter.h"

#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
// Same file as the output of the copy target mms_lite_ca_bundle.
constexpr char MMS_LITE_CA_BUNDLE_PATH[] = "/system/etc/ssl/certs/cacert.pem";
}  // namespace

std::string HttpDownloadAdapter::GetCaBundlePath()
{
    if (access(MMS_LITE_CA_BUNDLE_PATH, R_OK) != 0) {
        MMS_LOGE("CA bundle %{public}s is not readable, the server certificate cannot be verified",
            MMS_LITE_CA_BUNDLE_PATH);
    }
    return MMS_LITE_CA_BUNDLE_PATH;
}

}  // namespace ModelManagerService
}  // namespace OHOS
