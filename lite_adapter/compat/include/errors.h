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

#ifndef MMS_LITE_ERRORS_H
#define MMS_LITE_ERRORS_H

#include <cstdint>

using ErrCode = int;

constexpr int SUCCESS = 0;

enum SubSystemModuleId {
    SUBSYS_COMMON = 0,
    SUBSYS_AAFWK = 1,
    SUBSYS_ACCOUNT = 2,
    SUBSYS_AI = 3,
    SUBSYS_APPEXECFWK = 4,
    SUBSYS_APPLICATIONS = 5,
    SUBSYS_AUTH = 6,
    SUBSYS_BARRIERFREE = 7,
    SUBSYS_BIOMETRICS = 8,
    SUBSYS_CCRUNTIME = 9,
    SUBSYS_COMMUNICATION = 10,
    SUBSYS_DFX = 11,
    SUBSYS_DISTRIBUTEDDATA = 12,
    SUBSYS_DISTRIBUTEDDATAMNG = 13,
    SUBSYS_DISTRIBUTEDSCHEDULE = 14,
    SUBSYS_DRIVERS = 15,
    SUBSYS_GLOBAL = 16,
    SUBSYS_GRAPHIC = 17,
    SUBSYS_HDF = 18,
    SUBSYS_MULTIMEDIA = 19,
    SUBSYS_MULTIMODAINPUT = 20,
    SUBSYS_NOTIFICATION = 21,
    SUBSYS_POWERMGR = 22,
    SUBSYS_REQUEST = 23,
    SUBSYS_BUNDLE_FRAMEWORK = 24,
    SUBSYS_SAMGR = 25,
    SUBSYS_WINDOW = 26,
    SUBSYS_MSDP = 27,
    SUBSYS_MISC = 28,
    SUBSYS_STORAGE = 29,
    SUBSYS_TEST = 30,
    SUBSYS_UPDATE = 31,
    SUBSYS_USB = 32,
    SUBSYS_WEARABLE = 33,
    SUBSYS_WEARABLE_HDF = 34,
    SUBSYS_ACCOUNT_2 = 35,
    SUBSYS_SECURITY = 36,
};

constexpr ErrCode ErrCodeOffset(unsigned int subsystem, unsigned int module = 0)
{
    constexpr unsigned int SUBSYSTEM_BIT_NUM = 21;
    constexpr unsigned int MODULE_BIT_NUM = 16;
    return (subsystem << SUBSYSTEM_BIT_NUM) | (module << MODULE_BIT_NUM);
}

constexpr ErrCode BASE_ERR_OFFSET = ErrCodeOffset(SUBSYS_COMMON);

#endif // MMS_LITE_ERRORS_H
