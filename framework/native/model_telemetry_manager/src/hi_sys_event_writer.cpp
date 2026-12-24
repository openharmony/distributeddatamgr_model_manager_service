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

#include "hi_sys_event_writer.h"

#include "hisysevent.h"

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

int32_t HiSysEventWriter::Write(const std::string &domain, const std::string &eventName,
                                const TelemetryEventParams &params)
{
    int ret = HiviewDFX::HiSysEvent::Write(__FUNCTION__, __LINE__, domain, eventName,
        HiviewDFX::HiSysEvent::EventType::BEHAVIOR,
        "PNAMEID", params.pnameId,
        "PVERSIONID", params.pversionId,
        "MODEL_FILE_PATH", params.modelPath,
        "MODEL_ID", params.modelId,
        "MODEL_NAME", params.modelName,
        "MODEL_VERSION", params.modelVersion,
        "MODEL_EXTENSION", params.modelFormat,
        "MODEL_SIZE", params.modelRomSize,
        "MODEL_DOWNLOAD_COUNT", params.downloadCount,
        "MODEL_DELETE_COUNT", params.deleteCount);
    if (ret < 0) {
        MMS_LOGE("Write telemetry event failed, ret=%{public}d, event=%{public}s", ret, eventName.c_str());
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    if (ret > 0) {
        MMS_LOGE("Write telemetry event rejected by param check, retry will not help, ret=%{public}d, "
                  "event=%{public}s", ret, eventName.c_str());
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

}  // namespace ModelManagerService
}  // namespace OHOS
