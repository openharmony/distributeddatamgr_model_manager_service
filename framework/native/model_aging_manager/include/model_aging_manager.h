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

#ifndef MMS_MODEL_AGING_MANAGER_H
#define MMS_MODEL_AGING_MANAGER_H

#include <atomic>
#include <cstdint>
#include "mms_error_code.h"
#include "model_config_manager.h"

namespace OHOS {
namespace ModelManagerService {

// Model aging deletion: scan all model configs on service stop, delete model
// directories whose last-used time is older than the configured agingDays
// (default 90 days on misconfiguration). The scan is gated by the settings
// auto_clear_model_switch and a 24h minimum interval between scans.
class ModelAgingManager {
public:
    static ModelAgingManager &GetInstance();

    // Entry point wired into service OnStop. Runs one aging scan when the
    // global switch is on and the 24h gate allows it. Never blocks the stop
    // flow on scan errors: each model is isolated and failures only log.
    int32_t RunAgingScan();

    // 24h gate: true when a scan should run at the given time, false when the
    // last scan is within 24h or the clock rolled back (keep old value, skip).
    bool ShouldRunScan(int64_t nowMs);

    // Deletes one model dir when its last-used time exceeds the aging days.
    int32_t ProcessModel(const ModelConfig &modelConfig, int64_t nowMs);

    // True when the settings auto_clear_model_switch is on. Query failure
    // keeps the cached value (off) so no deletion happens on switch errors.
    bool IsGlobalSwitchOn();

private:
    // re-entry guard: at most one aging scan runs at any time, later callers skip
    std::atomic<bool> running_{false};

    ModelAgingManager() = default;
    ~ModelAgingManager() = default;
    ModelAgingManager(const ModelAgingManager &) = delete;
    ModelAgingManager &operator=(const ModelAgingManager &) = delete;
    ModelAgingManager(ModelAgingManager &&) = delete;
    ModelAgingManager &operator=(ModelAgingManager &&) = delete;

    int64_t NowMs() const;
    // Resolves the effective aging days; false when the model is exempt
    // (system basic) or aging is not configured.
    bool IsAgingCandidate(const ModelConfig &modelConfig, int32_t &agingDays);
    // True when the stored last-used time is older than the aging threshold.
    // Read failures, empty records and clock rollback all mean "not expired".
    bool IsModelExpired(const ModelConfig &modelConfig, int32_t agingDays, int64_t nowMs);
    // Removes the data-partition download record and resets the model status
    // after the dir is deleted; failures only log.
    void RemoveModelRecordAndStatus(const ModelConfig &modelConfig);
    // Resolves the dir to delete: the whole otaPath model dir when it ends with
    // the model name, otherwise the version-level dir (never the models root).
    std::string ResolveDeleteDir(const ModelConfig &modelConfig, const std::string &modelDir);
    // Records the delete telemetry after a successful removal; failures only log.
    void RecordAgingDeleteTelemetry(const ModelConfig &modelConfig, const std::string &deleteDir,
                                    uint64_t dirSize);
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_MODEL_AGING_MANAGER_H
