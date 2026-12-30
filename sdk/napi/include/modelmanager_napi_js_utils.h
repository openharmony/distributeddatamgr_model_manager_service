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

#ifndef MMS_NAPI_INCLUDE_MODEL_MANAGER_JS_UTILS_H
#define MMS_NAPI_INCLUDE_MODEL_MANAGER_JS_UTILS_H

#include <string>
#include <vector>

#include "model_download_info.h"
#include "napi/native_api.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
// Field length limits (bytes), aligned with the spec BR-1.
constexpr size_t MAX_MODEL_NAME_LENGTH = 256;
constexpr size_t MAX_MODEL_VERSION_LENGTH = 64;
constexpr size_t MAX_MODEL_PATH_LENGTH = 1024;
constexpr size_t MAX_EXT_PARAM_LENGTH = 4096;

// Convert a JS value to a UTF-8 string. Returns false on type mismatch.
bool Convert2String(napi_env env, napi_value value, std::string &out);

// Read the required string property of a JS object. Returns false on missing/invalid value.
bool GetStringProperty(napi_env env, napi_value object, const char *name, std::string &out);

// Read the optional string property of a JS object. Returns false on invalid value.
bool GetOptionalStringProperty(napi_env env, napi_value object, const char *name, std::string &out,
    size_t maxLength);

// Read the optional number (double) property of a JS object. Returns false on invalid value.
bool GetOptionalNumberProperty(napi_env env, napi_value object, const char *name, double &out);

/**
 * Convert a JS ModelInfo object to ModelDownloadInfo.
 * Returns true on success; returns false for empty/out-of-range modelName, out-of-range optional
 * fields, or wrong types (caller maps these to 401).
 */
bool ParseModelInfo(napi_env env, napi_value value, ModelDownloadInfo &info);

// Validate the model name (1-256 bytes).
bool IsValidModelName(const std::string &modelName);

// Convert ModelDownloadInfo to a JS ModelStatusInfo object (including errorCode when >= 0).
napi_value ConvertModelStatusInfo2Js(napi_env env, const ModelDownloadInfo &info, int32_t errorCode);

// Convert a ModelDownloadInfo list to a JS ModelStatusInfo array.
napi_value ConvertModelStatusInfoList2Js(napi_env env, const std::vector<ModelDownloadInfo> &infos);

// Create the ModelStatus enum object.
napi_value CreateModelStatusEnum(napi_env env);

// Create the DownloadAuthResult enum object.
napi_value CreateDownloadAuthResultEnum(napi_env env);
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_NAPI_INCLUDE_MODEL_MANAGER_JS_UTILS_H
