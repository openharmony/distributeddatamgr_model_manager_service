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

#include "model_aging_manager.h"

#include <chrono>
#include <ctime>
#include <exception>

#include "common.h"
#include "mms_base_rdb_helper.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "last_used_time_store.h"
#include "model_config_manager.h"
#include "model_install_size_store.h"
#include "model_lock_guard.h"
#include "model_status_manager.h"
#include "model_telemetry_manager.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
// agingDays misconfigured (explicit 0 / negative / invalid) falls back to default
constexpr int32_t DEFAULT_AGING_DAYS = 90;
// all time values are milliseconds since epoch, matching the telemetry writes
constexpr int64_t MS_PER_DAY = 24 * 60 * 60 * 1000;
// minimum interval between two aging scans
constexpr int64_t AGING_SCAN_INTERVAL_MS = MS_PER_DAY;
}  // namespace

ModelAgingManager &ModelAgingManager::GetInstance()
{
    static ModelAgingManager instance;
    return instance;
}

int64_t ModelAgingManager::NowMs() const
{
    auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

bool ModelAgingManager::IsGlobalSwitchOn()
{
    // Switch query failure and invalid values are both treated as off:
    // no deletion on unreadable/unrecognized switch state (EX-1/EX-2)
    return MmsBaseRdbHelper::GetInstance().IsAutoClearModelSwitchOn();
}

bool ModelAgingManager::ShouldRunScan(int64_t nowMs)
{
    int64_t lastScanTime = 0;
    bool isEmpty = false;
    LastUsedTimeStore &timeStore = LastUsedTimeStore::GetInstance();
    int32_t ret = timeStore.GetLastScanTime(lastScanTime, isEmpty);
    if (ret == static_cast<int32_t>(MMSError::E_OK) && !isEmpty) {
        if (lastScanTime > nowMs) {
            // clock rolled back: keep the old scan time and skip this round (EX-13)
            MMS_LOGW("Last scan time is ahead of now, skip this scan");
            return false;
        }
        if (nowMs - lastScanTime < AGING_SCAN_INTERVAL_MS) {
            MMS_LOGI("Last scan is within 24h, skip this scan");
            return false;
        }
        return true;
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // unreadable scan time is logged but still treated as overdue (EX-3)
        MMS_LOGW("Read last scan time failed, ret=%{public}d, treat as overdue", ret);
    }
    return true;
}

namespace {
// RAII release of the running_ flag so every return path re-arms the scan guard
class RunningFlagGuard {
public:
    explicit RunningFlagGuard(std::atomic<bool> &flag) : flag_(flag) {}
    ~RunningFlagGuard() { flag_.store(false); }
private:
    std::atomic<bool> &flag_;
};
}  // namespace

int32_t ModelAgingManager::RunAgingScan()
{
    MMS_LOGI("RunAgingScan enter");
    // CAS re-entry guard: overlapping scans are rejected, the later caller skips
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true)) {
        MMS_LOGW("Aging scan already running, skip this request");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    RunningFlagGuard runningGuard(running_);
    if (!IsGlobalSwitchOn()) {
        MMS_LOGI("Auto clear model switch is off, skip aging scan");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    int64_t nowMs = NowMs();
    if (!ShouldRunScan(nowMs)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::vector<ModelConfig> modelConfigs;
    ModelConfigManager::GetInstance().GetAllModelConfig(modelConfigs);
    for (const auto &modelConfig : modelConfigs) {
        // exceptions are disabled in this build; per-model isolation relies on
        // ProcessModel returning error codes instead of throwing (EX-5)
        ProcessModel(modelConfig, nowMs);
    }
    int32_t ret = LastUsedTimeStore::GetInstance().SetLastScanTime(nowMs);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // scan already ran; failing to persist only means the next run may repeat
        MMS_LOGE("Persist last scan time failed, ret=%{public}d", ret);
    }
    MMS_LOGI("RunAgingScan end");
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelAgingManager::IsAgingCandidate(const ModelConfig &modelConfig, int32_t &agingDays)
{
    const std::string &modelName = modelConfig.modelName;
    // reserved system basic models are never aged (EX-6)
    if (modelConfig.isSystemBasic) {
        MMS_LOGI("Model %{public}s is system basic, skip aging", modelName.c_str());
        return false;
    }
    // missing agingDays means aging not configured for this model (EX-4)
    if (modelConfig.agingDays <= 0 && !modelConfig.agingDaysMisconfigured) {
        MMS_LOGI("Model %{public}s aging not configured, skip aging", modelName.c_str());
        return false;
    }
    agingDays = modelConfig.agingDays;
    if (modelConfig.agingDays <= 0) {
        // misconfigured agingDays runs with the default (AC-1.2)
        MMS_LOGW("Model %{public}s agingDays misconfigured, aging with default %{public}d days",
            modelName.c_str(), DEFAULT_AGING_DAYS);
        agingDays = DEFAULT_AGING_DAYS;
    }
    return true;
}

bool ModelAgingManager::IsModelExpired(const ModelConfig &modelConfig, int32_t agingDays, int64_t nowMs)
{
    const std::string &modelName = modelConfig.modelName;
    int64_t lastUsedTime = 0;
    bool isEmpty = false;
    int32_t ret = LastUsedTimeStore::GetInstance().GetLastUsedTime(modelName, lastUsedTime, isEmpty);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // store not initialized / read failure: never delete, continue the scan (EX-9)
        MMS_LOGE("Get last used time for %{public}s failed, ret=%{public}d, skip aging",
            modelName.c_str(), ret);
        return false;
    }
    if (isEmpty) {
        // empty usage record: skip without deleting and without touching the record (EX-7)
        MMS_LOGW("Model %{public}s has no usage record, skip aging", modelName.c_str());
        return false;
    }
    if (lastUsedTime > nowMs) {
        // clock rolled back: keep the old value and skip this round (EX-13)
        MMS_LOGW("Model %{public}s last used time is ahead of now, skip aging", modelName.c_str());
        return false;
    }
    if (nowMs - lastUsedTime < static_cast<int64_t>(agingDays) * MS_PER_DAY) {
        MMS_LOGI("Model %{public}s not expired, skip aging", modelName.c_str());
        return false;
    }
    return true;
}

void ModelAgingManager::RemoveModelRecordAndStatus(const ModelConfig &modelConfig)
{
    const std::string &modelName = modelConfig.modelName;
    // the data-partition download record (model_ota_config.json) must go with the
    // dir, otherwise the next download resolves the stale record as "already
    // latest installed" and refuses to download; the ROM whitelist
    // (mms_model_list.json) is untouched
    std::vector<ModelConfig> removedConfig = { modelConfig };
    int32_t flushRet = ModelConfigManager::GetInstance().FlushModelConfig(removedConfig, false);
    if (flushRet != static_cast<int32_t>(MMSError::E_OK)) {
        // dir already deleted; a stale record only blocks a future re-download
        MMS_LOGE("Remove %{public}s from ota config failed, ret=%{public}d",
            modelName.c_str(), flushRet);
    }
    // a stale READY status would advertise a deleted model as usable; move it
    // back to UNDOWNLOADED (legal READY→UNDOWNLOADED transition)
    int32_t statusRet = ModelStatusManager::GetInstance().SetModelStatus(modelName,
        ModelStatus::UNDOWNLOADED);
    if (statusRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Reset %{public}s status to UNDOWNLOADED failed, ret=%{public}d",
            modelName.c_str(), statusRet);
    }
    // 老化删除同样同步清除安装大小记录：残留旧值会让查询路径对已删除模型上报体积
    int32_t sizeRet = ModelInstallSizeStore::GetInstance().RemoveInstallSize(modelName);
    if (sizeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Remove install size for aged model %{public}s failed, ret=%{public}d",
            modelName.c_str(), sizeRet);
    }
}

int32_t ModelAgingManager::ProcessModel(const ModelConfig &modelConfig, int64_t nowMs)
{
    const std::string &modelName = modelConfig.modelName;
    int32_t agingDays = 0;
    if (!IsAgingCandidate(modelConfig, agingDays)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    std::string modelDir = ModelConfigManager::GetInstallModelDir(modelConfig);
    if (modelDir.empty()) {
        // ROM preinstalled on the system partition: not an aging target
        MMS_LOGI("Model %{public}s is rom installed, skip aging", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (!FileUtils::IsExistPath(modelDir)) {
        // model not installed: nothing to age (EX-12)
        MMS_LOGI("Model %{public}s dir not exist, skip aging", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    if (!IsModelExpired(modelConfig, agingDays, nowMs)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    ModelLockGuard *guard = nullptr;
    int32_t ret = ModelLockGuard::TryLock(modelDir, guard);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        // locked by an active download/install: skip, next scan retries (EX-10)
        MMS_LOGW("Model %{public}s dir locked, skip aging, ret=%{public}d", modelName.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_OK);
    }
    MMS_LOGI("Model %{public}s lock acquired for aging", modelName.c_str());
    std::string deleteDir = ResolveDeleteDir(modelConfig, modelDir);
    uint64_t dirSize = FileUtils::GetModelDirSize(deleteDir);
    if (!FileUtils::DeleteDir(deleteDir)) {
        // deletion failure only affects this model, scan continues (EX-11)
        MMS_LOGE("Delete expired model %{public}s dir failed", modelName.c_str());
        delete guard;
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    MMS_LOGI("Expired model %{public}s dir deleted", modelName.c_str());
    RecordAgingDeleteTelemetry(modelConfig, deleteDir, dirSize);
    RemoveModelRecordAndStatus(modelConfig);
    delete guard;
    return static_cast<int32_t>(MMSError::E_OK);
}

std::string ModelAgingManager::ResolveDeleteDir(const ModelConfig &modelConfig,
                                                const std::string &modelDir)
{
    // delete the whole model dir (otaPath, i.e. models/<modelName>/) rather than only the
    // version-level dir, so no stale version dirs remain after aging
    std::string deleteDir = FileUtils::NormalizePath(modelConfig.otaPath + "/");
    while (!deleteDir.empty() && deleteDir.back() == '/') {
        deleteDir.pop_back();
    }
    // guard: only delete at the model-name level; a malformed otaPath must never wipe
    // the models root — fall back to the version-level dir in that case
    std::string nameSuffix = "/" + modelConfig.modelName;
    if (deleteDir.empty() || deleteDir.size() <= nameSuffix.size() ||
        deleteDir.compare(deleteDir.size() - nameSuffix.size(), nameSuffix.size(), nameSuffix) != 0) {
        deleteDir = modelDir;
    }
    return deleteDir;
}

void ModelAgingManager::RecordAgingDeleteTelemetry(const ModelConfig &modelConfig,
                                                   const std::string &deleteDir, uint64_t dirSize)
{
    // Record the delete telemetry after a successful removal; a failure only logs and
    // must not block the aging scan (BR-8-a).
    ModelConfig telemetryConfig = modelConfig;
    telemetryConfig.downloadPath = deleteDir;
    int32_t telemetryRet = ModelTelemetryManager::GetInstance().RecordDelete(
        modelConfig.modelName, telemetryConfig, dirSize);
    if (telemetryRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Record aging delete telemetry failed, model=%{public}s, ret=%{public}d",
            modelConfig.modelName.c_str(), telemetryRet);
    }
}

}  // namespace ModelManagerService
}  // namespace OHOS
