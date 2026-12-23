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

#include "datashare_helper.h"
#include "datashare_predicates.h"
#include "mms_base_rdb_helper.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "string_ex.h"
#include "uri.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr int32_t WLAN_AUTO_DOWNLOAD_SWITCH_OPEN = 1;
constexpr int32_t AUTO_CLEAR_MODEL_SWITCH_OPEN = 1;
const std::string KEYWORD = "KEYWORD";
const std::string VALUE = "VALUE";
const std::string WLAN_AUTO_DOWNLOAD_SWITCH = "wlan_auto_download_switch";
const std::string AUTO_CLEAR_MODEL_SWITCH = "auto_clear_model_switch";
const std::string SETTINGS_DATA_URI = "datashare:///com.ohos.settingsdata/entry/settingsdata/SETTINGSDATA?Proxy=true";
}

void MmsDataShareObserver::OnChange()
{
    MMS_LOGI("Recv wlan Auto switch value change, start read value");
    MmsBaseRdbHelper::GetInstance().LoadDataValue();
}

void MmsAutoClearDataShareObserver::OnChange()
{
    MMS_LOGI("Recv auto clear model switch value change, start read value");
    MmsBaseRdbHelper::GetInstance().LoadAutoClearModelSwitch();
}

void MmsBaseRdbHelper::LoadDataValue()
{
    std::shared_ptr<DataShare::DataShareHelper> helper = CreateDataShareHelper(SETTINGS_DATA_URI);
    MMS_CHECK_LOGE(helper != nullptr, "helper is nullptr");

    int32_t ret = RegisterWlanAutoSwitchObserver(helper);
    MMS_CHECK_LOGE(ret == DataShare::E_OK,
        "Register wlan Auto switch state change failed, ret=%{public}d", ret);

    isWlanAutoSwitch_.store(GetWlanAutoDownloadSwitch(helper));
}

MmsBaseRdbHelper &MmsBaseRdbHelper::GetInstance()
{
    static MmsBaseRdbHelper helper;
    return helper;
}

std::shared_ptr<DataShare::DataShareHelper> MmsBaseRdbHelper::CreateDataShareHelper(const std::string &uri)
{
    MMS_LOGI("MmsBaseRdbHelper::CreateDataShareHelper begin");

    DataShare::CreateOptions options;
    options.isProxy_ = true;
    auto helper = DataShare::DataShareHelper::Creator(uri, options);
    MMS_CHECK_RETURN_LOGE(helper != nullptr, nullptr, "Create dataShare helper failed");
    return helper;
}

bool MmsBaseRdbHelper::IsWlanAutoSwitchOn()
{
    // If SA start load switch value failed, retry
    if (!isRegister_.load()) {
        LoadDataValue();
    }
    return isWlanAutoSwitch_.load();
}

int32_t MmsBaseRdbHelper::RegisterWlanAutoSwitchObserver(const std::shared_ptr<DataShare::DataShareHelper> &helper)
{
    MMS_CHECK_RETURN_LOGE(helper != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "DataShareHelper ptr is null");
    bool expected = false;
    if (!isRegister_.compare_exchange_strong(expected, true)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    Uri wlanAutoSwitchUri(SETTINGS_DATA_URI + "&key=" + WLAN_AUTO_DOWNLOAD_SWITCH);
    sptr<MmsDataShareObserver> observer = new MmsDataShareObserver();
    int32_t ret = helper->RegisterObserver(wlanAutoSwitchUri, observer);
    if (ret != DataShare::E_OK) {
        isRegister_.store(false);
    }
    return ret;
}

bool MmsBaseRdbHelper::GetWlanAutoDownloadSwitch(const std::shared_ptr<DataShare::DataShareHelper> &helper)
{
    DataShare::DataSharePredicates predicates;
    std::vector<std::string> columns;
    predicates.EqualTo(KEYWORD, WLAN_AUTO_DOWNLOAD_SWITCH);
    Uri userSettingsDataUri(SETTINGS_DATA_URI);
    auto result = helper->Query(userSettingsDataUri, predicates, columns);
    if (result == nullptr) {
        MMS_LOGE("setting DB: query error");
        helper->Release();
        return false;
    }
    if (result->GoToFirstRow() != DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGE("GoToFirstRow failed");
        return false;
    }
    int32_t columnIndex = 0;
    std::string resultValue = "";
    if (result->GetColumnIndex(VALUE, columnIndex) != OHOS::DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGE("GetColumnIndex failed");
        return false;
    }
    if (result->GetString(columnIndex, resultValue) != OHOS::DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGE("GetString failed");
        return false;
    }
    result->Close();
    helper->Release();
    if (resultValue.empty()) {
        MMS_LOGE("resultValue is empty");
        return false;
    }
    MMS_LOGI("Query end resultValue is %{public}s", resultValue.c_str());
    int valueInt;
    if (!StrToInt(resultValue, valueInt)) {
        MMS_LOGE("resultValue is invalid");
        return false;
    }
    return valueInt == WLAN_AUTO_DOWNLOAD_SWITCH_OPEN;
}

void MmsBaseRdbHelper::LoadAutoClearModelSwitch()
{
    std::shared_ptr<DataShare::DataShareHelper> helper = CreateDataShareHelper(SETTINGS_DATA_URI);
    MMS_CHECK_LOGE(helper != nullptr, "helper is nullptr");

    int32_t ret = RegisterAutoClearSwitchObserver(helper);
    MMS_CHECK_LOGE(ret == DataShare::E_OK,
        "Register auto clear model switch state change failed, ret=%{public}d", ret);

    auto queryResult = QueryAutoClearModelSwitch(helper);
    switch (queryResult) {
        case AutoClearSwitchQueryResult::ON:
            isAutoClearSwitch_.store(true);
            break;
        case AutoClearSwitchQueryResult::OFF:
            isAutoClearSwitch_.store(false);
            break;
        case AutoClearSwitchQueryResult::NOT_FOUND:
            // switch row missing: treated as off, no default value creation
            // (InsertEx is unavailable in Proxy mode, verified on device)
            isAutoClearSwitch_.store(false);
            break;
        case AutoClearSwitchQueryResult::ERROR:
        default:
            // query itself failed: treated as off, no deletion on this scan (EX-1/BR-11)
            MMS_LOGW("Query auto clear model switch error, treat as off");
            isAutoClearSwitch_.store(false);
            break;
    }
}

bool MmsBaseRdbHelper::IsAutoClearModelSwitchOn()
{
    // If SA start load switch value failed, retry
    if (!isAutoClearRegistered_.load()) {
        LoadAutoClearModelSwitch();
    }
    return isAutoClearSwitch_.load();
}

int32_t MmsBaseRdbHelper::RegisterAutoClearSwitchObserver(const std::shared_ptr<DataShare::DataShareHelper> &helper)
{
    MMS_CHECK_RETURN_LOGE(helper != nullptr, static_cast<int32_t>(MMSError::E_NULL_POINTER),
        "DataShareHelper ptr is null");
    bool expected = false;
    if (!isAutoClearRegistered_.compare_exchange_strong(expected, true)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }

    Uri autoClearSwitchUri(SETTINGS_DATA_URI + "&key=" + AUTO_CLEAR_MODEL_SWITCH);
    sptr<MmsAutoClearDataShareObserver> observer = new MmsAutoClearDataShareObserver();
    int32_t ret = helper->RegisterObserver(autoClearSwitchUri, observer);
    if (ret != DataShare::E_OK) {
        isAutoClearRegistered_.store(false);
    }
    return ret;
}

MmsBaseRdbHelper::AutoClearSwitchQueryResult MmsBaseRdbHelper::QueryAutoClearModelSwitch(
    const std::shared_ptr<DataShare::DataShareHelper> &helper)
{
    DataShare::DataSharePredicates predicates;
    std::vector<std::string> columns;
    predicates.EqualTo(KEYWORD, AUTO_CLEAR_MODEL_SWITCH);
    Uri userSettingsDataUri(SETTINGS_DATA_URI);
    auto result = helper->Query(userSettingsDataUri, predicates, columns);
    if (result == nullptr) {
        MMS_LOGE("setting DB: query auto clear model switch error");
        helper->Release();
        return AutoClearSwitchQueryResult::ERROR;
    }
    if (result->GoToFirstRow() != DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGI("Auto clear model switch has no record in settings table");
        return AutoClearSwitchQueryResult::NOT_FOUND;
    }
    int32_t columnIndex = 0;
    std::string resultValue = "";
    if (result->GetColumnIndex(VALUE, columnIndex) != OHOS::DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGE("GetColumnIndex for auto clear model switch failed");
        return AutoClearSwitchQueryResult::ERROR;
    }
    if (result->GetString(columnIndex, resultValue) != OHOS::DataShare::E_OK) {
        result->Close();
        helper->Release();
        MMS_LOGE("GetString for auto clear model switch failed");
        return AutoClearSwitchQueryResult::ERROR;
    }
    result->Close();
    helper->Release();
    if (resultValue.empty()) {
        MMS_LOGE("Auto clear model switch resultValue is empty");
        return AutoClearSwitchQueryResult::ERROR;
    }
    MMS_LOGI("Auto clear model switch query end resultValue is %{public}s", resultValue.c_str());
    int valueInt;
    if (!StrToInt(resultValue, valueInt)) {
        MMS_LOGW("Auto clear model switch resultValue is invalid, treat as off");
        return AutoClearSwitchQueryResult::OFF;
    }
    if (valueInt != AUTO_CLEAR_MODEL_SWITCH_OPEN && valueInt != 0) {
        // valid integer but neither 0 nor 1 (e.g. 3): invalid value, treated as off (EX-2)
        MMS_LOGW("Auto clear model switch value is invalid, treat as off");
        return AutoClearSwitchQueryResult::OFF;
    }
    return valueInt == AUTO_CLEAR_MODEL_SWITCH_OPEN ? AutoClearSwitchQueryResult::ON
                                                    : AutoClearSwitchQueryResult::OFF;
}
}  // namespace ModelManagerService
}  // namespace OHOS
