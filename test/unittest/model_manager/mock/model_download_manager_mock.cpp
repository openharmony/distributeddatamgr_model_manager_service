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

#include "model_download_manager_mock.h"

#include "common_utils.h"
#include "mms_event_subscriber.h"
#include "mms_ffrt.h"
#include "ffrt.h"
#include "i_model_config_manager.h"
#include "model_status_manager.h"
#include "i_model_xml_parser.h"

namespace OHOS {
namespace ModelManagerService {

ModelStatusManager &ModelStatusManager::GetInstance()
{
    static ModelStatusManager instance;
    return instance;
}

ModelStatusManager::ModelStatusManager() = default;

int32_t ModelStatusManager::SetModelStatus(const std::string &modelName, const ModelStatus &status)
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->SetModelStatus(modelName, status);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

ModelStatus ModelStatusManager::GetModelStatus(const std::string &modelName)
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->GetModelStatus(modelName);
    }
    return ModelStatus::READY;
}

int32_t ModelStatusManager::InitModelStatus()
{
    if (auto mock = ModelStatusManagerMock::GetMock()) {
        return mock->InitModelStatus();
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t CommonUtils::CheckWlanState()
{
    if (auto mock = CommonUtilsMock::GetMock()) {
        return mock->CheckWlanState();
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

bool CommonUtils::IsWifiConnected()
{
    return true;
}

bool CommonUtils::IsWlanAutoSwitchOn()
{
    return true;
}

void CommonUtils::InitDataValue()
{
}

MMSTimer &MMSTimer::GetInstance()
{
    static MMSTimer instance;
    return instance;
}

MMSTimer::MMSTimer() : timerMutex_(), timerMap_(), queue_(nullptr)
{
    queue_ = std::make_shared<ffrt::queue>("MMSTimerTask");
}

MMSTimer::~MMSTimer()
{
    CancelAllTimer();
}

int32_t MMSTimer::StartTimer(const std::string &name, int32_t timeoutMs, TimerCallback callback)
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->StartTimer(name, timeoutMs, callback);
    }
    if (name.empty() || callback == nullptr) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    if (queue_ == nullptr) {
        return static_cast<int32_t>(MMSError::E_NULL_POINTER);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelTimer(const std::string &name)
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->CancelTimer(name);
    }
    if (name.empty()) {
        return static_cast<int32_t>(MMSError::E_INVALID_PARAM);
    }
    return static_cast<int32_t>(MMSError::E_OK);
}

int32_t MMSTimer::CancelAllTimer()
{
    if (auto mock = MMSTimerMock::GetMock()) {
        return mock->CancelAllTimer();
    }
    timerMap_.clear();
    return static_cast<int32_t>(MMSError::E_OK);
}

void MMSTimer::DelayUnloadSA()
{
}

void MMSTimer::SetKeepAliveChecker(KeepAliveChecker checker)
{
}

MmsCommonEventManager &MmsCommonEventManager::GetInstance()
{
    static MmsCommonEventManager instance;
    return instance;
}

bool MmsCommonEventManager::IsScreenOn()
{
    if (auto mock = MmsCommonEventManagerMock::GetMock()) {
        return mock->IsScreenOn();
    }
    return true;
}

void MmsCommonEventManager::RegisterEvent(MmsCommonEvent event, const EventCallbackFunc &callback)
{
    (void)event;
    (void)callback;
}

void MmsCommonEventManager::OnReceiveEventInner(const MmsCommonEvent &event)
{
    (void)event;
}

void MmsCommonEventManager::Subscribe()
{
}

void MmsCommonEventManager::UnSubscribe()
{
}

void MmsCommonEventManager::UnRegisterAllEvent()
{
}

}
}
