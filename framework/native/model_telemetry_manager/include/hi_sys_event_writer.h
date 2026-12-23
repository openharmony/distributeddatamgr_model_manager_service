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

#ifndef MMS_HI_SYS_EVENT_WRITER_H
#define MMS_HI_SYS_EVENT_WRITER_H

#include <cstdint>
#include <string>

namespace OHOS {
namespace ModelManagerService {

// Fixed reporter identity for the UE event. MMS is a system SA and has no
// application bundle name, so the process name and bundle version are used.
constexpr char TELEMETRY_PNAMEID[] = "mms_service";
constexpr char TELEMETRY_PVERSIONID[] = "1.0";

struct TelemetryEventParams {
    std::string modelPath;
    std::string modelId;
    std::string modelName;
    std::string modelVersion;
    std::string modelFormat;
    uint64_t modelRomSize = 0;
    int32_t downloadCount = 0;
    int32_t deleteCount = 0;
    std::string pnameId = TELEMETRY_PNAMEID;
    std::string pversionId = TELEMETRY_PVERSIONID;
};

class HiSysEventWriter {
public:
    static int32_t Write(const std::string &domain, const std::string &eventName,
                         const TelemetryEventParams &params);
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_HI_SYS_EVENT_WRITER_H
