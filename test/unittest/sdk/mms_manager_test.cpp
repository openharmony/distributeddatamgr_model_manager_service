/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#include <gmock/gmock.h>
#include <memory>
#include <vector>
#include <atomic>
#include "mms_manager.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "model_download_info.h"

#undef LOG_TAG
#define LOG_TAG "MMSManagerTest"

using namespace OHOS::ModelManagerService;
using namespace testing::ext;

#define private public

namespace OHOS {
namespace ModelManagerService {

class MMSManagerTest : public ::testing::Test {
protected:
    MMSManagerTest() {}
    ~MMSManagerTest() {}

    void SetUp() override
    {
    }

    void TearDown() override
    {
    }

    ModelDownloadInfo CreateModelDownloadInfo(const std::string& name, ScreenControl control)
    {
        ModelDownloadInfo info;
        info.SetName(name);
        info.SetScreenControl(control);
        return info;
    }

    static constexpr uint32_t MMS_SA_ID = 66524;
};

HWTEST_F(MMSManagerTest, MMSManager_SetDeathCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    bool callbackCalled = false;
    auto callback = [&callbackCalled]() {
        callbackCalled = true;
    };
    manager.SetDeathCallback(callback);
    EXPECT_NE(manager.callback_, nullptr);
    manager.ClearDeathCallback();
    EXPECT_EQ(manager.callback_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_ClearDeathCallback, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    auto callback = []() {};
    manager.SetDeathCallback(callback);
    EXPECT_NE(manager.callback_, nullptr);
    manager.ClearDeathCallback();
    EXPECT_EQ(manager.callback_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_TRUE(it->second.isTriggerDownload);
    EXPECT_EQ(it->second.resumeCount, 0);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload_False, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_false", ScreenControl::SCREEN_OFF_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, false);
    auto it = manager.downloadInfo_.find("test_model_false");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_FALSE(it->second.isTriggerDownload);
}

HWTEST_F(MMSManagerTest, MMSManager_SetModelIsTriggerDownload_PreserveModelInfo, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.downloadInfo_.clear();
    // Business triggers the download with the full modelInfo (screen + network).
    ModelDownloadInfo bizInfo = CreateModelDownloadInfo("test_model_preserve", ScreenControl::SCREEN_ON_ONLY);
    bizInfo.SetNetworkType(NetworkType::NETWORK_CELLULAR_AND_WIFI);
    manager.SetModelIsTriggerDownload(bizInfo, true);
    auto it = manager.downloadInfo_.find("test_model_preserve");
    ASSERT_NE(it, manager.downloadInfo_.end());
    it->second.resumeCount = 2;
    EXPECT_EQ(it->second.modelInfo.GetScreenControl(), ScreenControl::SCREEN_ON_ONLY);
    EXPECT_EQ(it->second.modelInfo.GetNetworkType(), NetworkType::NETWORK_CELLULAR_AND_WIFI);
 
    // Status callback arrives with a service-built info whose screen/network differ.
    ModelDownloadInfo cbInfo = CreateModelDownloadInfo("test_model_preserve", ScreenControl::SCREEN_OFF_ONLY);
    cbInfo.SetNetworkType(NetworkType::NETWORK_WIFI);
    manager.SetModelIsTriggerDownload(cbInfo, false);
    auto it2 = manager.downloadInfo_.find("test_model_preserve");
    ASSERT_NE(it2, manager.downloadInfo_.end());
    // The business-passed modelInfo and resumeCount must be preserved.
    EXPECT_FALSE(it2->second.isTriggerDownload);
    EXPECT_EQ(it2->second.modelInfo.GetScreenControl(), ScreenControl::SCREEN_ON_ONLY);
    EXPECT_EQ(it2->second.modelInfo.GetNetworkType(), NetworkType::NETWORK_CELLULAR_AND_WIFI);
    EXPECT_EQ(it2->second.resumeCount, 2);
}

HWTEST_F(MMSManagerTest, MMSManager_LoadSystemAbilityFail_NullProxy, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.LoadSystemAbilityFail();
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_OnRemoteSvrDied_RemoteObjectNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    wptr<IRemoteObject> remote;
    manager.OnRemoteSvrDied(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_ResetMmsProxy_NullProxy, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    sptr<IRemoteObject> remote;
    manager.ResetMmsProxy(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnAddSystemAbility_MMS_SA_ID, TestSize.Level1)
{
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    EXPECT_NO_FATAL_FAILURE(listener->OnAddSystemAbility(MMS_SA_ID, "device123"));
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnAddSystemAbility_Other_SA_ID, TestSize.Level1)
{
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    EXPECT_NO_FATAL_FAILURE(listener->OnAddSystemAbility(MMS_SA_ID + 1, "device123"));
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnRemoveSystemAbility_MMS_SA_ID, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    listener->OnRemoveSystemAbility(MMS_SA_ID, "device123");
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_SystemAbilityStatusChangeListener_OnRemoveSystemAbility_Other_SA_ID, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto listener = sptr<MMSManager::MMSSystemAbilityStatusChangeListener>::MakeSptr();
    ASSERT_NE(listener, nullptr);
    listener->OnRemoveSystemAbility(MMS_SA_ID + 1, "device123");
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_ScreenOff, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    manager.CommEventCallback(MmsCommonEvent::EVENT_SCREEN_OFF);
    EXPECT_FALSE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_ScreenOn, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    manager.CommEventCallback(MmsCommonEvent::EVENT_SCREEN_ON);
    EXPECT_TRUE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_CommEventCallback_UnknownEvent, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    manager.isScreenOn_.store(true);
    manager.CommEventCallback(static_cast<MmsCommonEvent>(999));
    EXPECT_TRUE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_ProcessDownLoadWithScreen_ProxyNotNull, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ProcessDownLoadWithScreen(true);
    EXPECT_TRUE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_ProcessDownLoadWithScreen_ProxyNull_NoDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, false);
    manager.ProcessDownLoadWithScreen(true);
    EXPECT_TRUE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_ProcessDownLoadWithScreen_ScreenOnOnly_NotScreenOn, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_screen_on", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ProcessDownLoadWithScreen(false);
    EXPECT_FALSE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_ProcessDownLoadWithScreen_ScreenOffOnly_IsScreenOn, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_screen_off", ScreenControl::SCREEN_OFF_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.ProcessDownLoadWithScreen(true);
    EXPECT_TRUE(manager.isScreenOn_.load());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_NoDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_no_download", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, false);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_no_download");
    EXPECT_NE(it, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_OverMaxResumeCount, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_max_resume", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    auto it = manager.downloadInfo_.find("test_model_max_resume");
    if (it != manager.downloadInfo_.end()) {
        it->second.resumeCount = 10;
    }
    manager.isScreenOn_.store(true);
    manager.ResumeDownloadingTask();
    auto it2 = manager.downloadInfo_.find("test_model_max_resume");
    EXPECT_NE(it2, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_ScreenOnOnly_NotScreenOn, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_resume_screen_on", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.isScreenOn_.store(false);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_resume_screen_on");
    EXPECT_NE(it, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_ScreenOffOnly_IsScreenOn, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_resume_screen_off", ScreenControl::SCREEN_OFF_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.isScreenOn_.store(true);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_resume_screen_off");
    EXPECT_NE(it, manager.downloadInfo_.end());
}

HWTEST_F(MMSManagerTest, MMSManager_ResumeDownloadingTask_TriggerDownload, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    manager.downloadInfo_.clear();
    ModelDownloadInfo modelInfo = CreateModelDownloadInfo("test_model_trigger", ScreenControl::SCREEN_ON_ONLY);
    manager.SetModelIsTriggerDownload(modelInfo, true);
    manager.isScreenOn_.store(true);
    manager.ResumeDownloadingTask();
    auto it = manager.downloadInfo_.find("test_model_trigger");
    EXPECT_NE(it, manager.downloadInfo_.end());
    EXPECT_EQ(it->second.resumeCount, 1);
}

HWTEST_F(MMSManagerTest, MMSManager_MMSRecipient_OnRemoteDied, TestSize.Level1)
{
    MMSManager& manager = MMSManager::GetInstance();
    manager.mmsProxy_ = nullptr;
    auto recipient = sptr<MMSManager::MMSRecipient>::MakeSptr();
    ASSERT_NE(recipient, nullptr);
    wptr<IRemoteObject> remote;
    recipient->OnRemoteDied(remote);
    EXPECT_EQ(manager.mmsProxy_, nullptr);
}

} // namespace ModelManagerService
} // namespace OHOS
