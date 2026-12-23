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

#ifndef OHOS_MMS_BASE_RDB_HELPER_H
#define OHOS_MMS_BASE_RDB_HELPER_H

#include "datashare_helper.h"

namespace OHOS::ModelManagerService {
class MmsDataShareObserver : public AAFwk::DataAbilityObserverStub {
public:
    MmsDataShareObserver() = default;
    ~MmsDataShareObserver() = default;
    void OnChange();
};
class MmsAutoClearDataShareObserver : public AAFwk::DataAbilityObserverStub {
public:
    MmsAutoClearDataShareObserver() = default;
    ~MmsAutoClearDataShareObserver() = default;
    void OnChange();
};
class MmsBaseRdbHelper {
public:
    static MmsBaseRdbHelper &GetInstance();
    void LoadDataValue();
    bool IsWlanAutoSwitchOn();
    void LoadAutoClearModelSwitch();
    bool IsAutoClearModelSwitchOn();

private:
    MmsBaseRdbHelper() = default;
    ~MmsBaseRdbHelper() = default;
    std::shared_ptr<DataShare::DataShareHelper> CreateDataShareHelper(const std::string &uri);
    int32_t RegisterWlanAutoSwitchObserver(const std::shared_ptr<DataShare::DataShareHelper> &helper);
    bool GetWlanAutoDownloadSwitch(const std::shared_ptr<DataShare::DataShareHelper> &helper);
    int32_t RegisterAutoClearSwitchObserver(const std::shared_ptr<DataShare::DataShareHelper> &helper);
    // Distinguishes query outcomes: ON/OFF read back, NOT_FOUND means the switch row
    // does not exist in the settings table yet, ERROR means the query itself failed.
    enum class AutoClearSwitchQueryResult {
        ON = 0,
        OFF,
        NOT_FOUND,
        ERROR,
    };
    AutoClearSwitchQueryResult QueryAutoClearModelSwitch(const std::shared_ptr<DataShare::DataShareHelper> &helper);

    std::atomic<bool> isWlanAutoSwitch_{false};
    std::atomic<bool> isRegister_{false};
    std::atomic<bool> isAutoClearSwitch_{false};
    std::atomic<bool> isAutoClearRegistered_{false};
};
} // OHOS::ModelManagerService
#endif // OHOS_MMS_BASE_RDB_HELPER_H