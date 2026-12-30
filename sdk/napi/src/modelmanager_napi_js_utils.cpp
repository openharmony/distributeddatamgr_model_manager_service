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

#include "modelmanager_napi_js_utils.h"

#include <cmath>

#include "mms_error_code.h"
#include "mms_logger.h"
#include "modelmanager_napi_error.h"
#include "napi/native_common.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {
bool IsUndefinedOrNull(napi_env env, napi_value value)
{
    napi_valuetype type = napi_undefined;
    NAPI_CALL_BASE(env, napi_typeof(env, value, &type), false);
    return type == napi_undefined || type == napi_null;
}

napi_status GetNamedProperty(napi_env env, napi_value object, const char *name, napi_value &out)
{
    napi_valuetype type = napi_undefined;
    napi_status status = napi_typeof(env, object, &type);
    if (status != napi_ok || type != napi_object) {
        return napi_invalid_arg;
    }
    return napi_get_named_property(env, object, name, &out);
}

void SetNamedProperty(napi_env env, napi_value object, const char *name, napi_value value)
{
    napi_set_named_property(env, object, name, value);
}

napi_value CreateString(napi_env env, const std::string &value)
{
    napi_value result = nullptr;
    napi_create_string_utf8(env, value.c_str(), value.size(), &result);
    return result;
}

napi_value CreateInt32(napi_env env, int32_t value)
{
    napi_value result = nullptr;
    napi_create_int32(env, value, &result);
    return result;
}

napi_value CreateInt64(napi_env env, int64_t value)
{
    napi_value result = nullptr;
    napi_create_int64(env, value, &result);
    return result;
}

napi_value CreateBool(napi_env env, bool value)
{
    napi_value result = nullptr;
    napi_get_boolean(env, value, &result);
    return result;
}
} // namespace

bool Convert2String(napi_env env, napi_value value, std::string &out)
{
    napi_valuetype type = napi_undefined;
    NAPI_CALL_BASE(env, napi_typeof(env, value, &type), false);
    if (type != napi_string) {
        return false;
    }
    size_t length = 0;
    NAPI_CALL_BASE(env, napi_get_value_string_utf8(env, value, nullptr, 0, &length), false);
    out.assign(length + 1, '\0');
    NAPI_CALL_BASE(env, napi_get_value_string_utf8(env, value, out.data(), length + 1, &length), false);
    out.resize(length);
    return true;
}

bool GetStringProperty(napi_env env, napi_value object, const char *name, std::string &out)
{
    napi_value value = nullptr;
    if (GetNamedProperty(env, object, name, value) != napi_ok || IsUndefinedOrNull(env, value)) {
        return false;
    }
    return Convert2String(env, value, out);
}

bool GetOptionalStringProperty(napi_env env, napi_value object, const char *name, std::string &out,
    size_t maxLength)
{
    napi_value value = nullptr;
    if (GetNamedProperty(env, object, name, value) != napi_ok || IsUndefinedOrNull(env, value)) {
        return true;
    }
    if (!Convert2String(env, value, out) || out.size() > maxLength) {
        return false;
    }
    return true;
}

bool GetOptionalNumberProperty(napi_env env, napi_value object, const char *name, double &out)
{
    napi_value value = nullptr;
    if (GetNamedProperty(env, object, name, value) != napi_ok || IsUndefinedOrNull(env, value)) {
        return true;
    }
    napi_valuetype type = napi_undefined;
    NAPI_CALL_BASE(env, napi_typeof(env, value, &type), false);
    if (type != napi_number) {
        return false;
    }
    NAPI_CALL_BASE(env, napi_get_value_double(env, value, &out), false);
    return std::isfinite(out) && out >= 0;
}

bool IsValidModelName(const std::string &modelName)
{
    return !modelName.empty() && modelName.size() <= MAX_MODEL_NAME_LENGTH;
}

bool ParseModelInfo(napi_env env, napi_value value, ModelDownloadInfo &info)
{
    std::string modelName;
    if (!GetStringProperty(env, value, "modelName", modelName) || !IsValidModelName(modelName)) {
        MMS_LOGE("Parse model info failed: invalid modelName");
        return false;
    }
    info.SetName(modelName);

    std::string version;
    if (!GetOptionalStringProperty(env, value, "modelVersion", version, MAX_MODEL_VERSION_LENGTH)) {
        MMS_LOGE("Parse model info failed: invalid modelVersion");
        return false;
    }
    info.SetVersion(version);

    std::string path;
    if (!GetOptionalStringProperty(env, value, "modelPath", path, MAX_MODEL_PATH_LENGTH)) {
        MMS_LOGE("Parse model info failed: invalid modelPath");
        return false;
    }
    info.SetPath(path);

    double modelSize = 0;
    if (!GetOptionalNumberProperty(env, value, "modelSize", modelSize)) {
        MMS_LOGE("Parse model info failed: invalid modelSize");
        return false;
    }
    info.SetModelSize(static_cast<uint64_t>(modelSize));

    std::string modelId;
    if (!GetOptionalStringProperty(env, value, "modelId", modelId, MAX_MODEL_NAME_LENGTH)) {
        MMS_LOGE("Parse model info failed: invalid modelId");
        return false;
    }
    info.SetModelId(modelId);

    std::string extParam;
    if (!GetOptionalStringProperty(env, value, "extParam", extParam, MAX_EXT_PARAM_LENGTH)) {
        MMS_LOGE("Parse model info failed: invalid extParam");
        return false;
    }
    info.SetExtParam(extParam);
    return true;
}

napi_value ConvertModelStatusInfo2Js(napi_env env, const ModelDownloadInfo &info, int32_t errorCode)
{
    napi_value result = nullptr;
    NAPI_CALL(env, napi_create_object(env, &result));
    SetNamedProperty(env, result, "modelName", CreateString(env, info.GetName()));
    SetNamedProperty(env, result, "modelVersion", CreateString(env, info.GetVersion()));
    SetNamedProperty(env, result, "modelPath", CreateString(env, info.GetPath()));
    SetNamedProperty(env, result, "modelSize", CreateInt64(env, static_cast<int64_t>(info.GetModelSize())));
    SetNamedProperty(env, result, "modelId", CreateString(env, info.GetModelId()));
    SetNamedProperty(env, result, "extParam", CreateString(env, info.GetExtParam()));
    SetNamedProperty(env, result, "status",
        CreateInt32(env, static_cast<int32_t>(info.GetStatus())));
    SetNamedProperty(env, result, "progress", CreateInt32(env, static_cast<int32_t>(info.GetProgress())));
    SetNamedProperty(env, result, "isEnabled", CreateBool(env, info.IsEnable()));
    if (errorCode > static_cast<int32_t>(MMSError::E_OK)) {
        SetNamedProperty(env, result, "errorCode", CreateInt32(env, MapMmsErrorToPublic(errorCode)));
    }
    return result;
}

napi_value ConvertModelStatusInfoList2Js(napi_env env, const std::vector<ModelDownloadInfo> &infos)
{
    napi_value result = nullptr;
    NAPI_CALL(env, napi_create_array_with_length(env, infos.size(), &result));
    for (size_t i = 0; i < infos.size(); ++i) {
        napi_value item = ConvertModelStatusInfo2Js(env, infos[i], static_cast<int32_t>(MMSError::E_OK));
        NAPI_CALL(env, napi_set_element(env, result, static_cast<uint32_t>(i), item));
    }
    return result;
}

napi_value CreateModelStatusEnum(napi_env env)
{
    napi_value result = nullptr;
    NAPI_CALL(env, napi_create_object(env, &result));
    auto set = [&env, &result](const char *name, ModelStatus value) {
        SetNamedProperty(env, result, name, CreateInt32(env, static_cast<int32_t>(value)));
    };
    set("UNKNOWN", ModelStatus::UNKNOWN);
    set("READY", ModelStatus::READY);
    set("UNDOWNLOADED", ModelStatus::UNDOWNLOADED);
    set("DOWNLOADING", ModelStatus::DOWNLOADING);
    set("DOWNLOAD_FAILED", ModelStatus::DOWNLOAD_FAILED);
    set("DOWNLOAD_PAUSED", ModelStatus::DOWNLOAD_PAUSED);
    set("NEED_UPDATE", ModelStatus::NEED_UPDATE);
    set("COPYING", ModelStatus::COPYING);
    set("COPY_FAILED", ModelStatus::COPY_FAILED);
    set("INSTALLING", ModelStatus::INSTALLING);
    set("INSTALL_FAILED", ModelStatus::INSTALL_FAILED);
    set("WAITING_AUTH", ModelStatus::WAITING_AUTH);
    set("DELETING", ModelStatus::DELETING);
    set("DELETE_FAILED", ModelStatus::DELETE_FAILED);
    return result;
}

napi_value CreateDownloadAuthResultEnum(napi_env env)
{
    napi_value result = nullptr;
    NAPI_CALL(env, napi_create_object(env, &result));
    SetNamedProperty(env, result, "DENIED", CreateInt32(env, static_cast<int32_t>(DownloadAuthResult::DENIED)));
    SetNamedProperty(env, result, "AUTHORIZED",
        CreateInt32(env, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED)));
    SetNamedProperty(env, result, "AUTHORIZED_WLAN",
        CreateInt32(env, static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN)));
    return result;
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
