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

#include "model_telemetry_manager.h"

#include <chrono>
#include <thread>
#include <vector>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "file_utils.h"
#include "hi_sys_event_writer.h"
#include "last_used_time_store.h"

namespace OHOS {
namespace ModelManagerService {

int32_t ModelTelemetryManager::persistRetryIntervalMs = ModelTelemetryManager::PERSIST_RETRY_INTERVAL_MS;

ModelTelemetryManager &ModelTelemetryManager::GetInstance()
{
    static ModelTelemetryManager instance;
    return instance;
}

int64_t ModelTelemetryManager::NowMs()
{
    auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
}

int32_t ModelTelemetryManager::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = TelemetryCacheStore::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Telemetry cache store init failed, ret=%{public}d", ret);
        return ret;
    }
    ret = LastUsedTimeStore::GetInstance().Init();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Last used time store init failed, ret=%{public}d", ret);
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelTelemetryManager::Deinit()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = TelemetryCacheStore::GetInstance().Deinit();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Telemetry cache store deinit failed, ret=%{public}d", ret);
    }
    ret = LastUsedTimeStore::GetInstance().Deinit();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Last used time store deinit failed, ret=%{public}d", ret);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelTelemetryManager::IsReportDue(int64_t now)
{
    int64_t lastReportTime = 0;
    int32_t ret = TelemetryCacheStore::GetInstance().GetLastReportTime(lastReportTime);
    // Missing, unreadable or rolled-back timestamp is always treated as due.
    if (ret != static_cast<int32_t>(MMSError::E_OK) || lastReportTime <= 0 || now < lastReportTime) {
        return true;
    }
    return (now - lastReportTime) >= REPORT_INTERVAL_MS;
}

int32_t ModelTelemetryManager::ReportModelUsage(const std::string &modelName)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (modelName.empty() || modelName.length() > MAX_MODEL_NAME_LENGTH) {
        MMS_LOGE("ReportModelUsage failed: invalid modelName.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    ModelConfig config;
    int32_t ret = ModelConfigManager::GetInstance().GetInstallModelConfig(modelName, config);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Get install model config failed, modelName=%{public}s, ret=%{public}d", modelName.c_str(), ret);
        return ret;
    }
    ret = PersistLastUsedTime(modelName);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Persist model usage failed, ret=%{public}d", ret);
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelTelemetryManager::PersistLastUsedTime(const std::string &modelName)
{
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    for (int32_t attempt = 0; attempt <= PERSIST_RETRY_TIMES; ++attempt) {
        ret = RefreshLastUsedTime(modelName);
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            return static_cast<int32_t>(MMSError::E_OK);
        }
        MMS_LOGW("Persist last used time failed, attempt=%{public}d, ret=%{public}d", attempt, ret);
        if (attempt < PERSIST_RETRY_TIMES) {
            std::this_thread::sleep_for(std::chrono::milliseconds(persistRetryIntervalMs));
        }
    }
    return static_cast<int32_t>(MMSError::E_FAULT);
}

int32_t ModelTelemetryManager::RefreshLastUsedTime(const std::string &modelName)
{
    if (modelName.empty() || modelName.length() > MAX_MODEL_NAME_LENGTH) {
        MMS_LOGE("RefreshLastUsedTime failed: invalid modelName.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    return LastUsedTimeStore::GetInstance().SetLastUsedTime(modelName, NowMs());
}

int32_t ModelTelemetryManager::RecordDownload(const ModelConfig &config, const std::string &installPath)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (config.modelName.empty()) {
        MMS_LOGE("RecordDownload failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    TelemetryRecord record;
    record.modelName = config.modelName;
    record.version = config.modelVersionCode;
    record.modelPath = installPath;
    record.modelId = config.modelId;
    record.modelFormat = ModelConfigManager::GetInstance().ConvertModelTypeToStr(config.modelType);
    record.modelRomSize = static_cast<int64_t>(FileUtils::GetModelDirSize(installPath));
    std::vector<TelemetryRecord> records;
    if (TelemetryCacheStore::GetInstance().GetAllRecords(records) == static_cast<int32_t>(MMSError::E_OK)) {
        for (const auto &item : records) {
            if (item.modelName == record.modelName && item.version == record.version) {
                record.downloadCnt = item.downloadCnt;
                record.deleteCnt = item.deleteCnt;
                break;
            }
        }
    }
    record.downloadCnt += 1;
    int32_t ret = TelemetryCacheStore::GetInstance().PutRecord(record);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("RecordDownload failed, ret=%{public}d", ret);
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelTelemetryManager::RecordDelete(const std::string &modelName, const ModelConfig &config, uint64_t romSize)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (modelName.empty()) {
        MMS_LOGE("RecordDelete failed: modelName is empty.");
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    TelemetryRecord record;
    record.modelName = modelName;
    record.version = config.modelVersionCode;
    record.modelPath = config.downloadPath;
    record.modelId = config.modelId;
    record.modelFormat = ModelConfigManager::GetInstance().ConvertModelTypeToStr(config.modelType);
    record.modelRomSize = static_cast<int64_t>(romSize);
    std::vector<TelemetryRecord> records;
    if (TelemetryCacheStore::GetInstance().GetAllRecords(records) == static_cast<int32_t>(MMSError::E_OK)) {
        for (const auto &item : records) {
            if (item.modelName == record.modelName && item.version == record.version) {
                record.downloadCnt = item.downloadCnt;
                record.deleteCnt = item.deleteCnt;
                break;
            }
        }
    }
    record.deleteCnt += 1;
    int32_t ret = TelemetryCacheStore::GetInstance().PutRecord(record);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("RecordDelete failed, ret=%{public}d", ret);
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t ModelTelemetryManager::FlushAndClear()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int64_t now = NowMs();
    if (!IsReportDue(now)) {
        MMS_LOGI("Telemetry report is not due, skip flush.");
        return static_cast<int32_t>(MMSError::E_OK);
    }
    std::vector<TelemetryRecord> records;
    int32_t ret = TelemetryCacheStore::GetInstance().GetAllRecords(records);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Get all telemetry records failed, ret=%{public}d", ret);
        return ret;
    }
    MMS_LOGI("Telemetry flush start, due records=%{public}zu", records.size());
    bool allSuccess = true;
    for (const auto &record : records) {
        if (!ReportSingleRecord(record)) {
            allSuccess = false;
        }
    }
    if (!allSuccess) {
        MMS_LOGW("Some telemetry events failed to write, keep last report timestamp.");
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    ret = TelemetryCacheStore::GetInstance().SetLastReportTime(now);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Set last report time failed, ret=%{public}d", ret);
        return ret;
    }
    MMS_LOGI("Telemetry flush done, reported=%{public}zu, lastReportTime=%{public}lld",
        records.size(), static_cast<long long>(now));
    return static_cast<int32_t>(MMSError::E_OK);
}

bool ModelTelemetryManager::ReportSingleRecord(const TelemetryRecord &record)
{
    TelemetryEventParams params;
    params.modelPath = record.modelPath;
    params.modelId = record.modelId;
    params.modelName = record.modelName;
    params.modelVersion = record.version;
    params.modelFormat = record.modelFormat;
    params.modelRomSize = static_cast<uint64_t>(record.modelRomSize);
    params.downloadCount = record.downloadCnt;
    params.deleteCount = record.deleteCnt;
    int32_t writeRet = HiSysEventWriter::Write(TELEMETRY_EVENT_DOMAIN, TELEMETRY_EVENT_NAME, params);
    if (writeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Write telemetry event failed, retry once, model=%{public}s, ret=%{public}d",
                  record.modelName.c_str(), writeRet);
        writeRet = HiSysEventWriter::Write(TELEMETRY_EVENT_DOMAIN, TELEMETRY_EVENT_NAME, params);
    }
    if (writeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Write telemetry event failed, model=%{public}s, ret=%{public}d", record.modelName.c_str(),
                  writeRet);
        return false;
    }
    int32_t removeRet = TelemetryCacheStore::GetInstance().RemoveRecord(record.modelName, record.version);
    if (removeRet != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGW("Remove telemetry record failed, model=%{public}s, version=%{public}s, ret=%{public}d",
                  record.modelName.c_str(), record.version.c_str(), removeRet);
    }
    return true;
}

}  // namespace ModelManagerService
}  // namespace OHOS
