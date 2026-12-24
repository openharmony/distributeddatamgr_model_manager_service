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

#ifndef MMS_MODEL_TELEMETRY_MANAGER_H
#define MMS_MODEL_TELEMETRY_MANAGER_H

#include <cstdint>
#include <mutex>
#include <string>

#include "model_config_manager.h"
#include "telemetry_cache_store.h"

namespace OHOS {
namespace ModelManagerService {

class ModelTelemetryManager {
public:
    static constexpr char TELEMETRY_EVENT_DOMAIN[] = "MODEL_MANAGER_UE";
    static constexpr char TELEMETRY_EVENT_NAME[] = "MODEL_OPERATION";
    static constexpr size_t MAX_MODEL_NAME_LENGTH = 256;
    static constexpr int64_t REPORT_INTERVAL_MS = 24 * 60 * 60 * 1000; // 24 hours
    static constexpr int32_t PERSIST_RETRY_TIMES = 3;
    static constexpr int32_t PERSIST_RETRY_INTERVAL_MS = 5000;
    // Mutable copy of PERSIST_RETRY_INTERVAL_MS so unit tests can shorten the retry sleep.
    static int32_t persistRetryIntervalMs;

    static ModelTelemetryManager &GetInstance();

    int32_t Init();
    int32_t Deinit();

    int32_t ReportModelUsage(const std::string &modelName);
    int32_t RefreshLastUsedTime(const std::string &modelName);
    int32_t RecordDownload(const ModelConfig &config, const std::string &installPath);
    int32_t RecordDelete(const std::string &modelName, const ModelConfig &config, uint64_t romSize);
    int32_t FlushAndClear();

private:
    ModelTelemetryManager() = default;
    ~ModelTelemetryManager() = default;
    ModelTelemetryManager(const ModelTelemetryManager &) = delete;
    ModelTelemetryManager &operator=(const ModelTelemetryManager &) = delete;
    ModelTelemetryManager(ModelTelemetryManager &&) = delete;
    ModelTelemetryManager &operator=(ModelTelemetryManager &&) = delete;

    static int64_t NowMs();
    bool IsReportDue(int64_t now);
    int32_t PersistLastUsedTime(const std::string &modelName);
    bool ReportSingleRecord(const TelemetryRecord &record);

    std::recursive_mutex mutex_;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_MODEL_TELEMETRY_MANAGER_H
