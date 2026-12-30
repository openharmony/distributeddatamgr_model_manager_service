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

#ifndef MMS_NAPI_INCLUDE_MODEL_MANAGER_PUBLIC_ERROR_H
#define MMS_NAPI_INCLUDE_MODEL_MANAGER_PUBLIC_ERROR_H

#include <string>

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
// Universal error codes (official universal error codes).
constexpr int32_t ERR_NO_PERMISSION = 201;
constexpr int32_t ERR_NOT_SYSTEM_APP = 202;
constexpr int32_t ERR_INVALID_PARAM = 401;
constexpr int32_t ERR_DEVICE_UNSUPPORTED = 801;

// Registered syscap number (3 digits, ID 370) used as the prefix of module public
// error codes; all module codes below are derived from it.
constexpr int32_t MMS_SYSCAP_CODE_PREFIX = 370;

// Build a public module code following the <syscap><FF><EEE> segmentation rule,
// e.g. MakeMmsPublicCode(2004) -> 37002004.
constexpr int32_t MakeMmsPublicCode(int32_t sectionAndCode)
{
    return MMS_SYSCAP_CODE_PREFIX * 100000 + sectionAndCode;
}

// Module public error codes (spec.md "错误码定义").
constexpr int32_t MMS_INTERNAL_SERVICE_ERROR = MakeMmsPublicCode(1001);      // xx01001
constexpr int32_t MMS_MODEL_PROCESS_ERROR = MakeMmsPublicCode(1002);         // xx01002
constexpr int32_t MMS_MODEL_NOT_FOUND = MakeMmsPublicCode(2001);             // xx02001
constexpr int32_t MMS_MODEL_NOT_PREINSTALLED = MakeMmsPublicCode(2002);      // xx02002
constexpr int32_t MMS_MODEL_NOT_SUPPORTED = MakeMmsPublicCode(2003);         // xx02003
constexpr int32_t MMS_NO_NEW_VERSION = MakeMmsPublicCode(2004);              // xx02004
constexpr int32_t MMS_INVALID_STATE = MakeMmsPublicCode(3001);               // xx03001
constexpr int32_t MMS_TASK_NOT_FOUND = MakeMmsPublicCode(3002);              // xx03002
constexpr int32_t MMS_WLAN_AUTO_DOWNLOAD_DISABLED = MakeMmsPublicCode(3003); // xx03003
constexpr int32_t MMS_NETWORK_UNAVAILABLE = MakeMmsPublicCode(3004);         // xx03004
constexpr int32_t MMS_NO_DISK_SPACE = MakeMmsPublicCode(3005);               // xx03005
constexpr int32_t MMS_WLAN_UNAVAILABLE = MakeMmsPublicCode(3006);            // xx03006
constexpr int32_t MMS_MODEL_IN_USE = MakeMmsPublicCode(3007);                // xx03007
constexpr int32_t MMS_WAITING_AUTH = MakeMmsPublicCode(4001);                // xx04001
constexpr int32_t MMS_USER_DENIED = MakeMmsPublicCode(4002);                 // xx04002
constexpr int32_t MMS_USER_AGREED = MakeMmsPublicCode(4003);                 // xx04003

// Device-type check for ERR_DEVICE_UNSUPPORTED (801): the model manager service only ships
// for phone / tablet / PC / 2in1 form factors; on any other device type the public APIs
// must fail fast with 801 before any parameter or IPC work starts.
// Mirrors base/msdp/device_status/frameworks: read const.product.devicetype and
// compare against the supported device-type list.
bool IsSupportedDeviceType();
// String overload (unit-testable without a real system parameter).
bool IsSupportedDeviceType(const std::string &deviceType);

/**
 * Map an internal MMSError to the public ArkTS error code.
 * Universal codes are reused (201/401). Module codes are converted to the public
 * <syscap><FF><EEE> range; the original MMSError is only recorded in the hilog and
 * must never be exposed to ArkTS callers.
 */
int32_t MapMmsErrorToPublic(int32_t mmsErrorCode);

// Build the BusinessError message (description + cause, without the internal MMSError).
std::string BuildErrorMessage(int32_t publicCode);
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_NAPI_INCLUDE_MODEL_MANAGER_PUBLIC_ERROR_H
