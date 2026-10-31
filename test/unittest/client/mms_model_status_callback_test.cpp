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
#include <gmock/gmock.h>
#include <memory>
#include "mms_error_code.h"
#include "mms_model_status_callback.h"
#include "mms_logger.h"
#include "model_download_info.h"
#include "model_status_callback_stub.h"

#undef LOG_TAG
#define LOG_TAG "MmsModelStatusCallbackTest"

using namespace testing::ext;
using namespace OHOS::ModelManagerService;

#define private public

namespace OHOS {
namespace ModelManagerService {

class MockModelStatusCallback : public IModelStatusCallback {
public:
    MOCK_METHOD2(OnModelStatusChanged, ErrCode(int32_t error, const ModelDownloadInfo &info));

    sptr<IRemoteObject> AsObject() override
    {
        return nullptr;
    }
};

class MmsModelStatusCallbackTest : public ::testing::Test {
protected:
    MmsModelStatusCallbackTest() {}
    ~MmsModelStatusCallbackTest() {}

    void SetUp() override
    {
    }

    void TearDown() override
    {
    }
};

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_Constructor, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    EXPECT_TRUE(callback.callbacks_.empty());
    EXPECT_TRUE(callback.status_.empty());
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_Destructor, TestSize.Level1)
{
    MmsModelStatusCallback* callback = new MmsModelStatusCallback();
    delete callback;
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_RegisterCallback_EmptyModelName, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<IModelStatusCallback> mockCallback = new MockModelStatusCallback();
    callback.RegisterCallback("", mockCallback);
    EXPECT_TRUE(callback.callbacks_.empty());
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_RegisterCallback_Success, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<IModelStatusCallback> mockCallback = new MockModelStatusCallback();
    callback.RegisterCallback("test_model", mockCallback);
    EXPECT_EQ(callback.callbacks_.size(), 1);
    EXPECT_NE(callback.callbacks_.find("test_model"), callback.callbacks_.end());
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_RegisterCallback_Multiple, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<IModelStatusCallback> mockCallback1 = new MockModelStatusCallback();
    sptr<IModelStatusCallback> mockCallback2 = new MockModelStatusCallback();
    callback.RegisterCallback("model1", mockCallback1);
    callback.RegisterCallback("model2", mockCallback2);
    EXPECT_EQ(callback.callbacks_.size(), 2);
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_EmptyCallbacks, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    ModelDownloadInfo info("test_model");
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NOT_REGISTER_CALLBACK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_CallbackNotFound, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<IModelStatusCallback> mockCallback = new MockModelStatusCallback();
    callback.RegisterCallback("registered_model", mockCallback);
    
    ModelDownloadInfo info("unregistered_model");
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NOT_REGISTER_CALLBACK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_ErrorNotOk, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_StatusReady, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::READY);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_NormalDownloading, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOADING);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_StatusUpdate, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::NEED_UPDATE);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(callback.status_["test_model"], ModelStatus::NEED_UPDATE);
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_DownloadPaused, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOAD_PAUSED);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_DownloadFailed, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("test_model", mockCallback);
    
    ModelDownloadInfo info("test_model");
    info.SetStatus(ModelStatus::DOWNLOAD_FAILED);
    int32_t ret = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::MANAGE_E_MODEL_DOWNLOAD_FAILED), info);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
}

HWTEST_F(MmsModelStatusCallbackTest, MmsModelStatusCallback_OnModelStatusChanged_MultipleModels, TestSize.Level1)
{
    MmsModelStatusCallback callback;
    sptr<MockModelStatusCallback> mockCallback1 = new MockModelStatusCallback();
    sptr<MockModelStatusCallback> mockCallback2 = new MockModelStatusCallback();
    EXPECT_CALL(*mockCallback1, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    EXPECT_CALL(*mockCallback2, OnModelStatusChanged).WillOnce(testing::Return(ERR_OK));
    callback.RegisterCallback("model1", mockCallback1);
    callback.RegisterCallback("model2", mockCallback2);
    
    ModelDownloadInfo info1("model1");
    info1.SetStatus(ModelStatus::DOWNLOADING);
    int32_t ret1 = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info1);
    EXPECT_EQ(ret1, static_cast<int32_t>(MMSError::E_OK));
    
    ModelDownloadInfo info2("model2");
    info2.SetStatus(ModelStatus::READY);
    int32_t ret2 = callback.OnModelStatusChanged(static_cast<int32_t>(MMSError::E_OK), info2);
    EXPECT_EQ(ret2, static_cast<int32_t>(MMSError::E_OK));
}

} // namespace ModelManagerService
} // namespace OHOS
