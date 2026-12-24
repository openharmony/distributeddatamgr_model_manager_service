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

#include "telemetry_cache_store.h"

#include <map>

#include "mms_error_code.h"
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

namespace {
const std::string TELEMETRY_CACHE_FILE_NAME = "mmsModelTelemetry";
const std::string KEY_FIELD_SEPARATOR = "__";

const std::map<TelemetryField, std::string> FIELD_NAME_MAP = {
    {TelemetryField::PATH, "path"},
    {TelemetryField::MODEL_ID, "modelId"},
    {TelemetryField::NAME, "name"},
    {TelemetryField::VERSION, "version"},
    {TelemetryField::FORMAT, "format"},
    {TelemetryField::ROM, "rom"},
    {TelemetryField::DOWNLOAD_CNT, "downloadCnt"},
    {TelemetryField::DELETE_CNT, "delCnt"},
};

std::string FieldToString(TelemetryField field)
{
    auto it = FIELD_NAME_MAP.find(field);
    return it != FIELD_NAME_MAP.end() ? it->second : "";
}

void FillRecordField(PreferenceStore &store, TelemetryRecord &record, const std::string &key,
                     const std::string &fieldName)
{
    if (fieldName == "path") {
        store.GetString(key, record.modelPath, "");
    } else if (fieldName == "modelId") {
        store.GetString(key, record.modelId, "");
    } else if (fieldName == "name") {
        store.GetString(key, record.modelName, record.modelName);
    } else if (fieldName == "version") {
        store.GetString(key, record.version, record.version);
    } else if (fieldName == "format") {
        store.GetString(key, record.modelFormat, "");
    } else if (fieldName == "rom") {
        int64_t value = 0;
        store.GetInt64(key, value, 0);
        record.modelRomSize = value;
    } else if (fieldName == "downloadCnt") {
        int64_t value = 0;
        store.GetInt64(key, value, 0);
        record.downloadCnt = static_cast<int32_t>(value);
    } else if (fieldName == "delCnt") {
        int64_t value = 0;
        store.GetInt64(key, value, 0);
        record.deleteCnt = static_cast<int32_t>(value);
    }
}
}  // namespace

TelemetryCacheStore::TelemetryCacheStore()
    : store_(std::make_unique<PreferenceStore>(TELEMETRY_CACHE_FILE_NAME))
{
}

TelemetryCacheStore::~TelemetryCacheStore()
{
    Deinit();
}

TelemetryCacheStore &TelemetryCacheStore::GetInstance()
{
    static TelemetryCacheStore instance;
    return instance;
}

std::string TelemetryCacheStore::MakeFieldKey(const std::string &modelName, const std::string &version,
                                              TelemetryField field)
{
    return modelName + KEY_FIELD_SEPARATOR + version + KEY_FIELD_SEPARATOR + FieldToString(field);
}

bool TelemetryCacheStore::IsValidKeyValue(const std::string &modelName, const std::string &version) const
{
    if (modelName.empty() || modelName.find(KEY_FIELD_SEPARATOR) != std::string::npos ||
        version.find(KEY_FIELD_SEPARATOR) != std::string::npos) {
        MMS_LOGE("Invalid telemetry key value, modelName or version contains separator or empty.");
        return false;
    }
    return true;
}

int32_t TelemetryCacheStore::Init()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->Init();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Telemetry cache store init failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t TelemetryCacheStore::Deinit()
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->Deinit();
    MMS_CHECK_RETURN_LOGE(ret == static_cast<int32_t>(MMSError::E_OK), ret, "Telemetry cache store deinit failed");
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t TelemetryCacheStore::PutRecord(const TelemetryRecord &record)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!IsValidKeyValue(record.modelName, record.version)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    auto putString = [&](TelemetryField field, const std::string &value) {
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            ret = store_->PutString(MakeFieldKey(record.modelName, record.version, field), value);
        }
    };
    auto putInt64 = [&](TelemetryField field, int64_t value) {
        if (ret == static_cast<int32_t>(MMSError::E_OK)) {
            ret = store_->PutInt64(MakeFieldKey(record.modelName, record.version, field), value);
        }
    };
    putString(TelemetryField::PATH, record.modelPath);
    putString(TelemetryField::MODEL_ID, record.modelId);
    putString(TelemetryField::NAME, record.modelName);
    putString(TelemetryField::VERSION, record.version);
    putString(TelemetryField::FORMAT, record.modelFormat);
    putInt64(TelemetryField::ROM, record.modelRomSize);
    putInt64(TelemetryField::DOWNLOAD_CNT, record.downloadCnt);
    putInt64(TelemetryField::DELETE_CNT, record.deleteCnt);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("PutRecord %{public}s failed, ret=%{public}d", record.modelName.c_str(), ret);
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    ret = store_->FlushSync();
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t TelemetryCacheStore::GetAllRecords(std::vector<TelemetryRecord> &records)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    records.clear();
    std::vector<std::string> keys;
    int32_t ret = store_->GetAllKeys(keys);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    std::map<std::pair<std::string, std::string>, TelemetryRecord> recordMap;
    for (const auto &key : keys) {
        if (key == META_LAST_REPORT_TS_KEY) {
            continue;
        }
        // key format: <modelName>__<version>__<field>
        size_t firstPos = key.find(KEY_FIELD_SEPARATOR);
        if (firstPos == std::string::npos) {
            continue;
        }
        size_t secondPos = key.find(KEY_FIELD_SEPARATOR, firstPos + KEY_FIELD_SEPARATOR.length());
        if (secondPos == std::string::npos) {
            continue;
        }
        std::string modelName = key.substr(0, firstPos);
        std::string version =
            key.substr(firstPos + KEY_FIELD_SEPARATOR.length(), secondPos - firstPos - KEY_FIELD_SEPARATOR.length());
        std::string fieldName = key.substr(secondPos + KEY_FIELD_SEPARATOR.length());
        auto &record = recordMap[std::make_pair(modelName, version)];
        record.modelName = modelName;
        record.version = version;
        FillRecordField(*store_, record, key, fieldName);
    }
    records.reserve(recordMap.size());
    for (auto &entry : recordMap) {
        records.push_back(entry.second);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t TelemetryCacheStore::RemoveRecord(const std::string &modelName, const std::string &version)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!IsValidKeyValue(modelName, version)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    // Best effort: keep deleting the remaining fields even if one delete fails, so no
    // partial key survives and resurrects a ghost record. Error codes are not bitmasks
    // (AI review #3), so only the first failure is remembered.
    int32_t ret = static_cast<int32_t>(MMSError::E_OK);
    for (const auto &fieldEntry : FIELD_NAME_MAP) {
        if (store_->Delete(MakeFieldKey(modelName, version, fieldEntry.first))
            != static_cast<int32_t>(MMSError::E_OK)) {
            ret = static_cast<int32_t>(MMSError::E_FAULT);
        }
    }
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return static_cast<int32_t>(MMSError::E_FAULT);
    }
    return store_->FlushSync();
}

int32_t TelemetryCacheStore::ClearField(const std::string &modelName, const std::string &version,
                                        TelemetryField field)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!IsValidKeyValue(modelName, version)) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    int32_t ret = store_->Delete(MakeFieldKey(modelName, version, field));
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return store_->FlushSync();
}

int32_t TelemetryCacheStore::GetLastReportTime(int64_t &lastReportTime)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    return store_->GetInt64(META_LAST_REPORT_TS_KEY, lastReportTime, 0);
}

int32_t TelemetryCacheStore::SetLastReportTime(int64_t lastReportTime)
{
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    int32_t ret = store_->PutInt64(META_LAST_REPORT_TS_KEY, lastReportTime);
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        return ret;
    }
    return store_->FlushSync();
}

}  // namespace ModelManagerService
}  // namespace OHOS
