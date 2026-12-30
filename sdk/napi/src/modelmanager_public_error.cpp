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

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "modelmanager_public_error.h"

#include "mms_error_code.h"
#include "parameters.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {
// System parameter holding the device type; read once per check (same as msdp).
const char *DEVICE_TYPE_PARA_NAME = "const.product.devicetype";
// The model manager service only supports phone, tablet, PC and 2in1 devices.
const std::vector<std::string> SUPPORT_DEVICE_TYPE = { "phone", "pc", "tablet", "2in1" };

struct PublicCodeMessage {
    int32_t code;
    const char *message;
};

// Public error code -> fixed user-visible message (table-driven to keep complexity low).
constexpr PublicCodeMessage PUBLIC_CODE_MESSAGES[] = {
    { ERR_NO_PERMISSION,
        "Permission verification failed. The application does not have the permission required to call the API." },
    { ERR_NOT_SYSTEM_APP, "Permission verification failed. A non-system application calls a system API." },
    { ERR_INVALID_PARAM,
        "Parameter error. Possible causes: 1. Mandatory parameters are left unspecified. "
        "2. Incorrect parameter types." },
    { ERR_DEVICE_UNSUPPORTED,
        "Capability not supported. Possible causes: 1. The hardware does not support the capability. "
        "2. The chip does not support the capability. 3. A dependent service feature is not supported." },
    { MMS_INTERNAL_SERVICE_ERROR, "Internal service error" },
    { MMS_MODEL_PROCESS_ERROR, "Model processing failed" },
    { MMS_MODEL_NOT_FOUND, "Model not found" },
    { MMS_MODEL_NOT_PREINSTALLED, "Model not installed" },
    { MMS_MODEL_NOT_SUPPORTED, "Model not supported" },
    { MMS_NO_NEW_VERSION, "No new version available" },
    { MMS_INVALID_STATE, "Operation not allowed in current state" },
    { MMS_TASK_NOT_FOUND, "Download task not found" },
    { MMS_WLAN_AUTO_DOWNLOAD_DISABLED, "WLAN auto download disabled" },
    { MMS_NETWORK_UNAVAILABLE, "Network unavailable" },
    { MMS_NO_DISK_SPACE, "Insufficient disk space." },
    { MMS_WLAN_UNAVAILABLE, "WLAN unavailable" },
    { MMS_WAITING_AUTH, "Waiting for download authorization" },
    { MMS_USER_DENIED, "The user has denied the download." },
    { MMS_USER_AGREED, "The user has authorized the download." },
};

// Sentinel: the error is not covered by this category and should be tried against the next one.
constexpr int32_t UNMAPPED = -1;

// Model processing internal errors (load/verify/install/file/JSON/plugin/cloudRom/runtime adapter).
// Service/framework internal errors are not listed: they fall through to the generic
// MMS_INTERNAL_SERVICE_ERROR default in MapMmsErrorToPublic.
constexpr MMSError MODEL_PROCESS_ERRORS[] = {
    MMSError::E_MODEL_LOAD_FAILED,
    MMSError::E_VERIFY_FAILED,
    MMSError::E_UNINSTALL_FAILED,
    MMSError::E_ZIP_FAULT,
    MMSError::E_HASH_MISMATCH,
    MMSError::E_MODEL_INCOMPATIBLE,
    MMSError::E_MODEL_VERIFY_FAILED,
    MMSError::E_DIRECTORY_CREATE_FAILED,
    MMSError::MANAGE_E_FILE_OPEN_FAILED,
    MMSError::MANAGE_E_FILE_READ_FAILED,
    MMSError::MANAGE_E_FILE_NOT_FOUND,
    MMSError::MANAGE_E_INVALID_FILE_PATH,
    MMSError::MANAGE_E_JSON_PARSE_ERROR,
    MMSError::MANAGE_E_JSON_ADD_ERROR,
    MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR,
    MMSError::MANAGE_E_INVALID_JSON_OBJECT,
    MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS,
    MMSError::MANAGE_E_INVALID_PARAMETERS_FIELD,
    MMSError::MANAGE_E_INVALID_MODEL_ITEM,
    MMSError::MANAGE_E_MISSING_REQUIRED_FIELD,
    MMSError::MANAGE_E_SHA256_INIT_FAILED,
    MMSError::MANAGE_E_SHA256_UPDATE_FAILED,
    MMSError::MANAGE_E_SHA256_FINAL_FAILED,
    MMSError::MANAGE_E_PLUGIN_CANNOT_CANCELED,
    MMSError::MANAGE_E_PLUGIN_CANNOT_PAUSE,
    MMSError::MANAGE_E_MODEL_INSTALL_FAILED,
    MMSError::MANAGE_E_MODEL_COPY_FAILED,
    MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED,
    MMSError::MANAGE_E_MODEL_READ_XML_FAILED,
    MMSError::MANAGE_E_PLUGIN_VERSION_ID_NOT_FOUND,
    MMSError::MANAGE_E_PLUGIN_NOT_DOWNLOAD_TASK,
    MMSError::MANAGE_E_PLUGIN_DOWNLOAD_COMPLETED,
    MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED,
    MMSError::MANAGE_E_PLUGIN_VERSION_ID_NOT_MATCH,
    MMSError::MANAGE_E_CLOUD_ROM_NOT_FOUND,
    MMSError::MANAGE_E_CLOUD_ROM_DOWNLOAD_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_INSTALL_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_APPLY_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_UNINSTALL_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_CALLBACK_NOT_REG,
    MMSError::MANAGE_E_CLOUD_ROM_PAUSE_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_CANCEL_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_GET_STATUS_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED,
    MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED,
    MMSError::ERR_MODEL_NOT_FOUND,
    MMSError::ERR_MODEL_NOT_LOADED,
    MMSError::ERR_MODEL_LOAD_FAILED,
    MMSError::ERR_MODEL_RUN_FAILED,
    MMSError::ERR_MODEL_ALREADY_LOADED,
    MMSError::ERR_MODEL_NOT_SUPPORTED,
    MMSError::ERR_MODEL_INVALID_INPUT,
    MMSError::ERR_MODEL_INVALID_OUTPUT,
    MMSError::ERR_MODEL_INPUT_FAILED,
    MMSError::ERR_MODEL_OUTPUT_FAILED,
    MMSError::ERR_MODEL_STATUS_INVALID,
    MMSError::ERR_MODEL_ADAPTER_CREATE_FAILED,
    MMSError::ERR_INVALID_MODEL_CONFIG,
};

const char *GetPublicCodeMessage(int32_t publicCode)
{
    for (const auto &entry : PUBLIC_CODE_MESSAGES) {
        if (entry.code == publicCode) {
            return entry.message;
        }
    }
    return "Model manager request failed";
}

// Model configuration / download authorization errors.
int32_t MapConfigError(MMSError mmsErrorCode)
{
    switch (mmsErrorCode) {
        case MMSError::E_MODEL_NOT_SUPPORT:
            return MMS_MODEL_NOT_SUPPORTED;
        case MMSError::E_MODEL_NOT_FOUND:
        case MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND:
            return MMS_MODEL_NOT_FOUND;
        case MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL:
            return MMS_MODEL_NOT_PREINSTALLED;
        case MMSError::MANAGE_E_MODEL_NO_NEW_VERSION:
            return MMS_NO_NEW_VERSION;
        case MMSError::MANAGE_E_WAITING_AUTH:
            return MMS_WAITING_AUTH;
        case MMSError::MANAGE_E_USER_DENIED:
            return MMS_USER_DENIED;
        case MMSError::MANAGE_USER_AGREE:
            return MMS_USER_AGREED;
        default:
            return UNMAPPED;
    }
}

// Download execution / state errors.
int32_t MapDownloadStateError(MMSError mmsErrorCode)
{
    switch (mmsErrorCode) {
        case MMSError::E_INVALID_STATE:
        case MMSError::E_TASK_PAUSED:
        case MMSError::MANAGE_E_MODEL_INVALID_STATUS:
        // Installing/copying is a state conflict: same public code as invalid state.
        case MMSError::MANAGE_E_MODEL_INSTALLING:
            return MMS_INVALID_STATE;
        case MMSError::E_MODEL_IN_USE:
            return MMS_MODEL_IN_USE;
        case MMSError::E_TASK_NOT_FOUND:
        // The download engine has no task record for the model (pause/cancel/download/resume).
        case MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND:
            return MMS_TASK_NOT_FOUND;
        case MMSError::E_BAD_INTERNET:
        case MMSError::E_NETWORK_UNAVAILABLE:
            return MMS_NETWORK_UNAVAILABLE;
        case MMSError::E_NO_DISK_SPACE:
            return MMS_NO_DISK_SPACE;
        case MMSError::E_WLAN_UNAVAILABLE:
            return MMS_WLAN_UNAVAILABLE;
        case MMSError::E_WLAN_SWITCH_CLOSE:
            return MMS_WLAN_AUTO_DOWNLOAD_DISABLED;
        default:
            return UNMAPPED;
    }
}

template<size_t N>
bool IsInList(const MMSError (&list)[N], MMSError value)
{
    return std::find(list, list + N, value) != list + N;
}
} // namespace

bool IsSupportedDeviceType(const std::string &deviceType)
{
    return std::find(SUPPORT_DEVICE_TYPE.begin(), SUPPORT_DEVICE_TYPE.end(), deviceType) !=
        SUPPORT_DEVICE_TYPE.end();
}

bool IsSupportedDeviceType()
{
    std::string deviceType = OHOS::system::GetParameter(DEVICE_TYPE_PARA_NAME, "");
    return IsSupportedDeviceType(deviceType);
}

int32_t MapMmsErrorToPublic(int32_t mmsErrorCode)
{
    auto error = static_cast<MMSError>(mmsErrorCode);
    switch (error) {
        case MMSError::E_OK:
            return static_cast<int32_t>(MMSError::E_OK);
        // Universal error codes.
        case MMSError::E_NO_PERMISSION:
            return ERR_NO_PERMISSION;
        case MMSError::E_INVALID_PARAM:
            return ERR_INVALID_PARAM;
        default:
            break;
    }
    int32_t publicCode = MapConfigError(error);
    if (publicCode == UNMAPPED) {
        publicCode = MapDownloadStateError(error);
    }
    if (publicCode == UNMAPPED && IsInList(MODEL_PROCESS_ERRORS, error)) {
        publicCode = MMS_MODEL_PROCESS_ERROR;
    }
    if (publicCode == UNMAPPED) {
        // Internal service errors and any unknown internal code are folded together.
        publicCode = MMS_INTERNAL_SERVICE_ERROR;
    }
    return publicCode;
}

std::string BuildErrorMessage(int32_t publicCode)
{
    return GetPublicCodeMessage(publicCode);
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
