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

#include <gtest/gtest.h>

#include <string>

#include "mms_error_code.h"
#include "modelmanager_napi_error.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {
using testing::ext::TestSize;

constexpr int32_t MMS_MANAGE_BASE = 28192768; // 0x01AE3000

int32_t Map(MMSError err)
{
    return MapMmsErrorToPublic(static_cast<int32_t>(err));
}
} // namespace

// ---------- Public code segmentation rule (spec.md "错误码定义") ----------

// The syscap prefix is a temporary 3-digit placeholder until the real syscap number is registered.
HWTEST(ModelManagerNapiErrorTest, SyscapPrefixIsThreeDigits, TestSize.Level1)
{
    ASSERT_GE(MMS_SYSCAP_CODE_PREFIX, 100);
    ASSERT_LE(MMS_SYSCAP_CODE_PREFIX, 999);
}

// <syscap><FF><EEE>: MakeMmsPublicCode(2004) -> 37002004 (syscap ID 370).
HWTEST(ModelManagerNapiErrorTest, MakeMmsPublicCodeSegmentation, TestSize.Level1)
{
    EXPECT_EQ(MakeMmsPublicCode(1001), 37001001);
    EXPECT_EQ(MakeMmsPublicCode(2004), 37002004);
    EXPECT_EQ(MakeMmsPublicCode(4003), 37004003);
}

// Each module code is derived from the same placeholder prefix so the real syscap
// number only requires updating MMS_SYSCAP_CODE_PREFIX.
HWTEST(ModelManagerNapiErrorTest, ModuleCodesDerivedFromPrefix, TestSize.Level1)
{
    EXPECT_EQ(MMS_INTERNAL_SERVICE_ERROR, MakeMmsPublicCode(1001));
    EXPECT_EQ(MMS_MODEL_PROCESS_ERROR, MakeMmsPublicCode(1002));
    EXPECT_EQ(MMS_MODEL_NOT_FOUND, MakeMmsPublicCode(2001));
    EXPECT_EQ(MMS_MODEL_NOT_PREINSTALLED, MakeMmsPublicCode(2002));
    EXPECT_EQ(MMS_MODEL_NOT_SUPPORTED, MakeMmsPublicCode(2003));
    EXPECT_EQ(MMS_NO_NEW_VERSION, MakeMmsPublicCode(2004));
    EXPECT_EQ(MMS_INVALID_STATE, MakeMmsPublicCode(3001));
    EXPECT_EQ(MMS_TASK_NOT_FOUND, MakeMmsPublicCode(3002));
    EXPECT_EQ(MMS_WLAN_AUTO_DOWNLOAD_DISABLED, MakeMmsPublicCode(3003));
    EXPECT_EQ(MMS_NETWORK_UNAVAILABLE, MakeMmsPublicCode(3004));
    EXPECT_EQ(MMS_NO_DISK_SPACE, MakeMmsPublicCode(3005));
    EXPECT_EQ(MMS_WLAN_UNAVAILABLE, MakeMmsPublicCode(3006));
    EXPECT_EQ(MMS_WAITING_AUTH, MakeMmsPublicCode(4001));
    EXPECT_EQ(MMS_USER_DENIED, MakeMmsPublicCode(4002));
    EXPECT_EQ(MMS_USER_AGREED, MakeMmsPublicCode(4003));
}

// ---------- Universal error codes are reused directly ----------

HWTEST(ModelManagerNapiErrorTest, MapUniversalCodes, TestSize.Level1)
{
    EXPECT_EQ(MapMmsErrorToPublic(static_cast<int32_t>(MMSError::E_NO_PERMISSION)), ERR_NO_PERMISSION); // 201
    EXPECT_EQ(MapMmsErrorToPublic(static_cast<int32_t>(MMSError::E_INVALID_PARAM)), ERR_INVALID_PARAM); // 401
}

// ---------- E_OK ----------

HWTEST(ModelManagerNapiErrorTest, MapOk, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_OK), 0);
}

// ---------- Model configuration (spec xx02xxx) ----------

HWTEST(ModelManagerNapiErrorTest, MapModelConfiguration, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_MODEL_NOT_SUPPORT), MMS_MODEL_NOT_SUPPORTED);
    EXPECT_EQ(Map(MMSError::E_MODEL_NOT_FOUND), MMS_MODEL_NOT_FOUND);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_TYPE_NOT_FOUND), MMS_MODEL_NOT_FOUND);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL), MMS_MODEL_NOT_PREINSTALLED);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_NO_NEW_VERSION), MMS_NO_NEW_VERSION);
    // Regression for the on-device leak: internal 28192774 must never reach ArkTS.
    EXPECT_EQ(MapMmsErrorToPublic(MMS_MANAGE_BASE + 6), MMS_NO_NEW_VERSION);
    EXPECT_NE(MapMmsErrorToPublic(MMS_MANAGE_BASE + 6), MMS_MANAGE_BASE + 6);
}

// ---------- Download authorization (spec xx04xxx) ----------

HWTEST(ModelManagerNapiErrorTest, MapDownloadAuthorization, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::MANAGE_E_WAITING_AUTH), MMS_WAITING_AUTH);
    EXPECT_EQ(Map(MMSError::MANAGE_E_USER_DENIED), MMS_USER_DENIED);
    EXPECT_EQ(Map(MMSError::MANAGE_USER_AGREE), MMS_USER_AGREED);
}

// ---------- Download execution (spec xx03xxx) ----------

HWTEST(ModelManagerNapiErrorTest, MapDownloadExecution, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_INVALID_STATE), MMS_INVALID_STATE);
    EXPECT_EQ(Map(MMSError::E_TASK_PAUSED), MMS_INVALID_STATE);
    EXPECT_EQ(Map(MMSError::E_TASK_NOT_FOUND), MMS_TASK_NOT_FOUND);
    // The download engine reports "no task record" with its own internal code; it is the
    // reachable producer of xx03002 (pause/cancel/download/resume on a missing task).
    EXPECT_EQ(Map(MMSError::MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND), MMS_TASK_NOT_FOUND);
    // "Model is installing" was retired: installing/copying is a state conflict and is
    // mapped to the same public code as invalid state.
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_INSTALLING), MMS_INVALID_STATE);
    EXPECT_EQ(Map(MMSError::E_BAD_INTERNET), MMS_NETWORK_UNAVAILABLE);
    EXPECT_EQ(Map(MMSError::E_NETWORK_UNAVAILABLE), MMS_NETWORK_UNAVAILABLE);
    EXPECT_EQ(Map(MMSError::E_NO_DISK_SPACE), MMS_NO_DISK_SPACE);
    EXPECT_EQ(Map(MMSError::E_WLAN_UNAVAILABLE), MMS_WLAN_UNAVAILABLE);
    EXPECT_EQ(Map(MMSError::E_WLAN_SWITCH_CLOSE), MMS_WLAN_AUTO_DOWNLOAD_DISABLED);
}

// ---------- Retired codes have no public counterpart ----------

// The IPC layer has neither request timeouts nor rate limiting, so E_TIMEOUT_OVERFLOW
// and E_TOO_MANY_REQUESTS have no dedicated public code and fall through to xx01001.
HWTEST(ModelManagerNapiErrorTest, RetiredTimeoutAndRateLimitCodesFallBackToInternal, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_TOO_MANY_REQUESTS), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_TIMEOUT_OVERFLOW), MMS_INTERNAL_SERVICE_ERROR);
}

// ---------- Service/framework internal errors -> xx01001 ----------

HWTEST(ModelManagerNapiErrorTest, MapInternalServiceErrors, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_FAULT), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_NULL_POINTER), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_MALLOC_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_INIT_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_NOT_INIT), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_MODEL_REQUEST_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_TIMER_TASK_NOT_FOUND), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_NOT_REGISTER_CALLBACK), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_SERVICE_DIE), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_START_TIMER_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_DESTROY_TIMER_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_NO_MORE_TASKS), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::E_MODEL_MODEL_INVALID_STATUS), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::SERVICE_E_IPC_WRITE_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::SERVICE_E_IPC_READ_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::SERVICE_E_IPC_SEND_REQUEST_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::SERVICE_E_IPC_UNSUPPORTED_COMMAND), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::SERVICE_E_IPC_RESPOND_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_MODEL_TYPE), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_MODEL_ID), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_CONFIG_EMPTY), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_RELEASED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_LOAD_IN_INIT), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_LOAD_IN_ERROR), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_LOAD_INVALID_STATE), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_RUN_NOT_IN_LOADED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_BUSY), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_UNLOAD_INVALID_STATE), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_INVALID_STATUS), MMS_INVALID_STATE);
    EXPECT_EQ(Map(MMSError::E_MODEL_IN_USE), MMS_MODEL_IN_USE);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_SET_STATUS_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_DOWNLOAD_STATE_CHANGE), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_START_DIALOG_FAILED), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_NO_WINDOW), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_WINDOW_NOT_FOCUS), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_USER_SWITCH_PAUSED), MMS_INTERNAL_SERVICE_ERROR);
}

// ---------- Model processing internal errors -> xx01002 ----------

HWTEST(ModelManagerNapiErrorTest, MapModelProcessErrors, TestSize.Level1)
{
    EXPECT_EQ(Map(MMSError::E_MODEL_LOAD_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_VERIFY_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_UNINSTALL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_ZIP_FAULT), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_HASH_MISMATCH), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_MODEL_INCOMPATIBLE), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_MODEL_VERIFY_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::E_DIRECTORY_CREATE_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_FILE_OPEN_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_FILE_READ_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_FILE_NOT_FOUND), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_FILE_PATH), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_JSON_PARSE_ERROR), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_JSON_ADD_ERROR), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_LIST_PARSE_ERROR), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_JSON_OBJECT), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_MODEL_PARAMETERS), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_PARAMETERS_FIELD), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_INVALID_MODEL_ITEM), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MISSING_REQUIRED_FIELD), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_SHA256_INIT_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_SHA256_UPDATE_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_SHA256_FINAL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_CANNOT_CANCELED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_CANNOT_PAUSE), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_INSTALL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_COPY_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_MODEL_READ_XML_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_VERSION_ID_NOT_FOUND), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_NOT_DOWNLOAD_TASK), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_DOWNLOAD_COMPLETED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_VERIFY_SIGN_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_PLUGIN_VERSION_ID_NOT_MATCH), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_NOT_FOUND), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_DOWNLOAD_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_INSTALL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_APPLY_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_UNINSTALL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_CALLBACK_NOT_REG), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_PAUSE_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_CANCEL_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_GET_STATUS_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_CHECK_VERSION_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_NOT_FOUND), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_NOT_LOADED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_LOAD_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_RUN_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_ALREADY_LOADED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_NOT_SUPPORTED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_INVALID_INPUT), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_INVALID_OUTPUT), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_INPUT_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_OUTPUT_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_STATUS_INVALID), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_MODEL_ADAPTER_CREATE_FAILED), MMS_MODEL_PROCESS_ERROR);
    EXPECT_EQ(Map(MMSError::ERR_INVALID_MODEL_CONFIG), MMS_MODEL_PROCESS_ERROR);
}

// ---------- Unknown internal codes fall back to xx01001, never pass through ----------

HWTEST(ModelManagerNapiErrorTest, MapUnknownErrors, TestSize.Level1)
{
    EXPECT_EQ(MapMmsErrorToPublic(MMS_MANAGE_BASE + 123), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(MapMmsErrorToPublic(MMS_MANAGE_BASE + 99999), MMS_INTERNAL_SERVICE_ERROR); // beyond all layers
    EXPECT_EQ(MapMmsErrorToPublic(0x7FFFFFFF), MMS_INTERNAL_SERVICE_ERROR);
    EXPECT_EQ(MapMmsErrorToPublic(-1), MMS_INTERNAL_SERVICE_ERROR);
    // A mapped result must never equal a raw MMS internal Manage-layer value.
    EXPECT_NE(MapMmsErrorToPublic(MMS_MANAGE_BASE), MMS_MANAGE_BASE);
}

// ---------- Messages must not leak internal MMS error codes ----------

HWTEST(ModelManagerNapiErrorTest, BuildErrorMessageHasNoInternalCode, TestSize.Level1)
{
    for (int32_t code : {MMS_INTERNAL_SERVICE_ERROR, MMS_MODEL_PROCESS_ERROR,
             MMS_MODEL_NOT_FOUND, MMS_MODEL_NOT_PREINSTALLED, MMS_MODEL_NOT_SUPPORTED,
             MMS_NO_NEW_VERSION, MMS_INVALID_STATE, MMS_TASK_NOT_FOUND,
             MMS_NETWORK_UNAVAILABLE, MMS_NO_DISK_SPACE, MMS_WLAN_UNAVAILABLE,
             MMS_WLAN_AUTO_DOWNLOAD_DISABLED, MMS_WAITING_AUTH, MMS_USER_DENIED, MMS_USER_AGREED,
             ERR_NO_PERMISSION, ERR_NOT_SYSTEM_APP, ERR_INVALID_PARAM, ERR_DEVICE_UNSUPPORTED}) {
        std::string message = BuildErrorMessage(code);
        EXPECT_FALSE(message.empty());
        // The message is derived from the public code only; internal MMSError digits must not appear.
        EXPECT_EQ(message.find("2819"), std::string::npos);
        EXPECT_EQ(message.find("internal error"), std::string::npos);
        EXPECT_EQ(message.find("caused by"), std::string::npos);
    }
}

HWTEST(ModelManagerNapiErrorTest, BuildErrorMessagePerCode, TestSize.Level1)
{
    EXPECT_NE(BuildErrorMessage(MMS_NO_NEW_VERSION).find("No new version"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_MODEL_NOT_FOUND).find("Model not found"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_TASK_NOT_FOUND).find("Download task not found"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_WAITING_AUTH).find("Waiting"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_USER_DENIED).find("denied"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_WLAN_AUTO_DOWNLOAD_DISABLED).find("disabled"), std::string::npos);
    EXPECT_NE(BuildErrorMessage(MMS_INTERNAL_SERVICE_ERROR).find("Internal service error"), std::string::npos);
    // Unknown public code falls back to a generic message instead of leaking anything.
    EXPECT_FALSE(BuildErrorMessage(0x12345678).empty());
}

// ---------- Device type check for 801 (ERR_DEVICE_UNSUPPORTED) ----------
// Reference: base/msdp/device_status/frameworks — only supported form factors may call the APIs.

HWTEST(ModelManagerNapiErrorTest, SupportedDeviceTypes, TestSize.Level1)
{
    // The model manager service ships on phone, tablet, PC and 2in1 only.
    EXPECT_TRUE(IsSupportedDeviceType("phone"));
    EXPECT_TRUE(IsSupportedDeviceType("pc"));
    EXPECT_TRUE(IsSupportedDeviceType("tablet"));
    EXPECT_TRUE(IsSupportedDeviceType("2in1"));
}

HWTEST(ModelManagerNapiErrorTest, UnsupportedDeviceTypes, TestSize.Level1)
{
    EXPECT_FALSE(IsSupportedDeviceType("car"));
    EXPECT_FALSE(IsSupportedDeviceType("watch"));
    EXPECT_FALSE(IsSupportedDeviceType(""));
    EXPECT_FALSE(IsSupportedDeviceType("Phone")); // case-sensitive, as the system parameter is
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
