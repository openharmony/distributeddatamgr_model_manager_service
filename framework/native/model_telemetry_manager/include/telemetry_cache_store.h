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

#ifndef MMS_TELEMETRY_CACHE_STORE_H
#define MMS_TELEMETRY_CACHE_STORE_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "preference_store.h"

namespace OHOS {
namespace ModelManagerService {

enum class TelemetryField {
    PATH,
    MODEL_ID,
    NAME,
    VERSION,
    FORMAT,
    ROM,
    DOWNLOAD_CNT,
    DELETE_CNT,
};

struct TelemetryRecord {
    std::string modelName;
    std::string version;
    std::string modelPath;
    std::string modelId;
    std::string modelFormat;
    int64_t modelRomSize = 0;
    int32_t downloadCnt = 0;
    int32_t deleteCnt = 0;
};

class TelemetryCacheStore {
public:
    static constexpr const char *META_LAST_REPORT_TS_KEY = "__META_LAST_REPORT_TS__";

    static TelemetryCacheStore &GetInstance();

    static std::string MakeFieldKey(const std::string &modelName, const std::string &version,
                                    TelemetryField field);

    int32_t Init();
    int32_t Deinit();

    int32_t PutRecord(const TelemetryRecord &record);
    int32_t GetAllRecords(std::vector<TelemetryRecord> &records);
    int32_t RemoveRecord(const std::string &modelName, const std::string &version);
    int32_t ClearField(const std::string &modelName, const std::string &version, TelemetryField field);
    int32_t GetLastReportTime(int64_t &lastReportTime);
    int32_t SetLastReportTime(int64_t lastReportTime);

private:
    TelemetryCacheStore();
    ~TelemetryCacheStore();
    TelemetryCacheStore(const TelemetryCacheStore &) = delete;
    TelemetryCacheStore &operator=(const TelemetryCacheStore &) = delete;
    TelemetryCacheStore(TelemetryCacheStore &&) = delete;
    TelemetryCacheStore &operator=(TelemetryCacheStore &&) = delete;

    bool IsValidKeyValue(const std::string &modelName, const std::string &version) const;

    std::unique_ptr<PreferenceStore> store_;
    std::recursive_mutex mutex_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_TELEMETRY_CACHE_STORE_H
