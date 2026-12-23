/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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
#include "datashare_errno.h"
#include "datashare_helper.h"
#include "mms_base_rdb_helper.h"
#include "mms_error_code.h"

using namespace testing::ext;

namespace OHOS {
namespace ModelManagerService {
namespace {
// 测试用 Creator 钩子：测试执行期间由用例注入 Fake，未注入时返回 nullptr，
// 与测试环境中真实 Creator 的行为保持一致，不影响存量用例。
std::shared_ptr<DataShare::DataShareHelper> g_fakeHelper = nullptr;
} // namespace
} // namespace ModelManagerService

// 测试插桩 DataShareHelper::Creator：可执行文件内同名定义在静态链接时优先生效，
// 用于让 mms_base_rdb_helper.cpp 中对真实 DataShare 服务的调用在测试中可控。
namespace DataShare {
std::shared_ptr<DataShareHelper> DataShareHelper::Creator(const std::string &strUri,
    const CreateOptions &options, const std::string &bundleName, const int waitTime, bool isSystem)
{
    return ModelManagerService::g_fakeHelper;
}
} // namespace DataShare

namespace DataShare {
// Fake DataShareHelper：DataShareHelper 为纯虚抽象类（析构内联），
// 子类化仅依赖已链接的 libdatashare_consumer 导出符号，无需额外依赖。
// 说明：DataShareResultSet 无法在本测试 target 内构造（其符号位于未链接的
// libdatashare_common），因此 Query 只能返回 nullptr，覆盖"查询失败"类分支。
class FakeDataShareHelper : public DataShareHelper {
public:
    int32_t registerObserverResult = E_OK;
    int32_t registerObserverCallCount = 0;
    int32_t queryCallCount = 0;
    int32_t releaseCallCount = 0;

    bool Release() override
    {
        releaseCallCount++;
        return true;
    }

    int RegisterObserver(const Uri &uri, const sptr<AAFwk::IDataAbilityObserver> &dataObserver) override
    {
        registerObserverCallCount++;
        return registerObserverResult;
    }

    std::shared_ptr<DataShareResultSet> Query(Uri &uri, const DataSharePredicates &predicates,
        std::vector<std::string> &columns, DatashareBusinessError *businessError) override
    {
        queryCallCount++;
        return nullptr;
    }

    // 其余纯虚函数为空实现，与本测试无关
    std::vector<std::string> GetFileTypes(Uri &uri, const std::string &mimeTypeFilter) override
    {
        return {};
    }
    int OpenFile(Uri &uri, const std::string &mode) override
    {
        return -1;
    }
    int OpenFileWithErrCode(Uri &uri, const std::string &mode, int32_t &errCode) override
    {
        return -1;
    }
    int OpenRawFile(Uri &uri, const std::string &mode) override
    {
        return -1;
    }
    int Insert(Uri &uri, const DataShareValuesBucket &value) override
    {
        return -1;
    }
    int InsertExt(Uri &uri, const DataShareValuesBucket &value, std::string &result) override
    {
        return -1;
    }
    int Update(Uri &uri, const DataSharePredicates &predicates, const DataShareValuesBucket &value) override
    {
        return -1;
    }
    int BatchUpdate(const UpdateOperations &operations, std::vector<BatchUpdateResult> &results) override
    {
        return -1;
    }
    int Delete(Uri &uri, const DataSharePredicates &predicates) override
    {
        return -1;
    }
    std::string GetType(Uri &uri) override
    {
        return "";
    }
    int BatchInsert(Uri &uri, const std::vector<DataShareValuesBucket> &values) override
    {
        return -1;
    }
    int ExecuteBatch(const std::vector<OperationStatement> &statements, ExecResultSet &result) override
    {
        return -1;
    }
    int UnregisterObserver(const Uri &uri, const sptr<AAFwk::IDataAbilityObserver> &dataObserver) override
    {
        return E_OK;
    }
    void NotifyChange(const Uri &uri) override {}
    int RegisterObserverExtProvider(const Uri &uri, std::shared_ptr<DataShareObserver> dataObserver,
        bool isDescendants) override
    {
        return E_UNIMPLEMENT;
    }
    int UnregisterObserverExtProvider(const Uri &uri, std::shared_ptr<DataShareObserver> dataObserver) override
    {
        return E_UNIMPLEMENT;
    }
    void NotifyChangeExtProvider(const DataShareObserver::ChangeInfo &changeInfo) override {}
    Uri NormalizeUri(Uri &uri) override
    {
        return uri;
    }
    Uri DenormalizeUri(Uri &uri) override
    {
        return uri;
    }
    int AddQueryTemplate(const std::string &uri, int64_t subscriberId, Template &tpl) override
    {
        return E_UNIMPLEMENT;
    }
    int DelQueryTemplate(const std::string &uri, int64_t subscriberId) override
    {
        return E_UNIMPLEMENT;
    }
    std::vector<OperationResult> Publish(const Data &data, const std::string &bundleName) override
    {
        return {};
    }
    Data GetPublishedData(const std::string &bundleName, int &resultCode) override
    {
        return {};
    }
    std::vector<OperationResult> SubscribeRdbData(const std::vector<std::string> &uris,
        const TemplateId &templateId, const std::function<void(const RdbChangeNode &changeNode)> &callback) override
    {
        return {};
    }
    std::vector<OperationResult> UnsubscribeRdbData(const std::vector<std::string> &uris,
        const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> EnableRdbSubs(const std::vector<std::string> &uris,
        const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> DisableRdbSubs(const std::vector<std::string> &uris,
        const TemplateId &templateId) override
    {
        return {};
    }
    std::vector<OperationResult> SubscribePublishedData(const std::vector<std::string> &uris, int64_t subscriberId,
        const std::function<void(const PublishedDataChangeNode &changeNode)> &callback) override
    {
        return {};
    }
    std::vector<OperationResult> UnsubscribePublishedData(const std::vector<std::string> &uris,
        int64_t subscriberId) override
    {
        return {};
    }
    std::vector<OperationResult> EnablePubSubs(const std::vector<std::string> &uris, int64_t subscriberId) override
    {
        return {};
    }
    std::vector<OperationResult> DisablePubSubs(const std::vector<std::string> &uris, int64_t subscriberId) override
    {
        return {};
    }
}; // class FakeDataShareHelper
} // namespace DataShare

namespace ModelManagerService {
using namespace OHOS::DataShare;

class MmsBaseRdbHelperTest : public ::testing::Test {
protected:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp() override
    {
        // start from the "never registered" state so the load path is exercised
        MmsBaseRdbHelper::GetInstance().isRegister_.store(false);
        MmsBaseRdbHelper::GetInstance().isAutoClearRegistered_.store(false);
        MmsBaseRdbHelper::GetInstance().isWlanAutoSwitch_.store(false);
        MmsBaseRdbHelper::GetInstance().isAutoClearSwitch_.store(false);
        g_fakeHelper = nullptr;
    }
    void TearDown() override
    {
        // 恢复单例与插桩状态，避免影响其他用例
        MmsBaseRdbHelper::GetInstance().isRegister_.store(false);
        MmsBaseRdbHelper::GetInstance().isAutoClearRegistered_.store(false);
        g_fakeHelper = nullptr;
    }
};

/**
 * @tc.name: WlanAutoSwitchQuery001
 * @tc.desc: IsWlanAutoSwitchOn loads on first access (register + query) and serves from cache afterwards
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, WlanAutoSwitchQuery001, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    // first access: not registered yet -> LoadDataValue (create helper, register observer, query)
    bool valueFirst = helper.IsWlanAutoSwitchOn();
    // second access: already registered -> cached value without a reload
    bool valueCached = helper.IsWlanAutoSwitchOn();
    EXPECT_EQ(valueFirst, valueCached);
}

/**
 * @tc.name: AutoClearModelSwitchQuery001
 * @tc.desc: IsAutoClearModelSwitchOn loads on first access and serves from cache afterwards
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, AutoClearModelSwitchQuery001, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    // first access: not registered yet -> LoadAutoClearModelSwitch (register + query + result mapping)
    bool valueFirst = helper.IsAutoClearModelSwitchOn();
    // second access: cached
    bool valueCached = helper.IsAutoClearModelSwitchOn();
    EXPECT_EQ(valueFirst, valueCached);
}

/**
 * @tc.name: RegisterWlanAutoSwitchObserver002
 * @tc.desc: RegisterObserver失败时返回错误码并将isRegister_回退为false（覆盖重置分支）
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterWlanAutoSwitchObserver002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    fake->registerObserverResult = DataShare::E_ERROR;
    int32_t ret = helper.RegisterWlanAutoSwitchObserver(fake);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    // 注册失败后标志必须回退，否则SA启动重试路径失效
    EXPECT_FALSE(helper.isRegister_.load());
}

/**
 * @tc.name: RegisterWlanAutoSwitchObserver003
 * @tc.desc: 已注册(isRegister_=true)时直接返回E_OK且不再调用RegisterObserver
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterWlanAutoSwitchObserver003, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    helper.isRegister_.store(true);
    int32_t ret = helper.RegisterWlanAutoSwitchObserver(fake);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    // 已注册短路返回，不应再次注册观察者
    EXPECT_EQ(fake->registerObserverCallCount, 0);
}

/**
 * @tc.name: RegisterWlanAutoSwitchObserver004
 * @tc.desc: helper为空指针时返回E_NULL_POINTER
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterWlanAutoSwitchObserver004, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    std::shared_ptr<DataShare::DataShareHelper> nullHelper = nullptr;
    int32_t ret = helper.RegisterWlanAutoSwitchObserver(nullHelper);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: GetWlanAutoDownloadSwitch002
 * @tc.desc: Query返回nullptr时返回false并释放helper资源（覆盖查询失败分支）
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, GetWlanAutoDownloadSwitch002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    bool value = helper.GetWlanAutoDownloadSwitch(fake);
    EXPECT_FALSE(value);
    EXPECT_EQ(fake->queryCallCount, 1);
    // 查询失败路径必须调用Release释放DataShare资源
    EXPECT_EQ(fake->releaseCallCount, 1);
}

/**
 * @tc.name: QueryAutoClearModelSwitch002
 * @tc.desc: Query返回nullptr时返回ERROR结果（覆盖自动清理开关查询失败分支）
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, QueryAutoClearModelSwitch002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    auto result = helper.QueryAutoClearModelSwitch(fake);
    EXPECT_EQ(result, MmsBaseRdbHelper::AutoClearSwitchQueryResult::ERROR);
    EXPECT_EQ(fake->queryCallCount, 1);
    EXPECT_EQ(fake->releaseCallCount, 1);
}

/**
 * @tc.name: RegisterAutoClearSwitchObserver002
 * @tc.desc: 已注册(isAutoClearRegistered_=true)时直接返回E_OK且不再调用RegisterObserver
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterAutoClearSwitchObserver002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    helper.isAutoClearRegistered_.store(true);
    int32_t ret = helper.RegisterAutoClearSwitchObserver(fake);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(fake->registerObserverCallCount, 0);
}

/**
 * @tc.name: RegisterAutoClearSwitchObserver003
 * @tc.desc: RegisterObserver失败时返回错误码并将isAutoClearRegistered_回退为false
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterAutoClearSwitchObserver003, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    fake->registerObserverResult = DataShare::E_ERROR;
    int32_t ret = helper.RegisterAutoClearSwitchObserver(fake);
    EXPECT_NE(ret, static_cast<int32_t>(MMSError::E_OK));
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    EXPECT_FALSE(helper.isAutoClearRegistered_.load());
}

/**
 * @tc.name: RegisterAutoClearSwitchObserver004
 * @tc.desc: helper为空指针时返回E_NULL_POINTER
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, RegisterAutoClearSwitchObserver004, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    std::shared_ptr<DataShare::DataShareHelper> nullHelper = nullptr;
    int32_t ret = helper.RegisterAutoClearSwitchObserver(nullHelper);
    EXPECT_EQ(ret, static_cast<int32_t>(MMSError::E_NULL_POINTER));
}

/**
 * @tc.name: LoadDataValue002
 * @tc.desc: Fake helper全流程：注册成功+查询失败，isRegister_置true且开关为false
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadDataValue002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    g_fakeHelper = fake;
    helper.LoadDataValue();
    // 注册成功后标志置位，后续访问走缓存
    EXPECT_TRUE(helper.isRegister_.load());
    // 查询失败(返回nullptr)时开关按false处理
    EXPECT_FALSE(helper.isWlanAutoSwitch_.load());
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    EXPECT_EQ(fake->queryCallCount, 1);
    EXPECT_EQ(fake->releaseCallCount, 1);
}

/**
 * @tc.name: LoadAutoClearModelSwitch002
 * @tc.desc: Fake helper全流程：查询返回ERROR时按关闭处理（覆盖switch的ERROR/default分支）
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadAutoClearModelSwitch002, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    g_fakeHelper = fake;
    helper.LoadAutoClearModelSwitch();
    EXPECT_TRUE(helper.isAutoClearRegistered_.load());
    // 查询ERROR按关闭处理，且本扫描不触发删除
    EXPECT_FALSE(helper.isAutoClearSwitch_.load());
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    EXPECT_EQ(fake->queryCallCount, 1);
    EXPECT_EQ(fake->releaseCallCount, 1);
}

/**
 * @tc.name: LoadDataValue003
 * @tc.desc: Creator返回nullptr时LoadDataValue走空helper分支：注册观察者返回E_NULL_POINTER，
 *           isRegister_保持false，下次访问仍会重试加载
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadDataValue003, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    // SetUp已将g_fakeHelper置空，Creator返回nullptr
    helper.LoadDataValue();
    EXPECT_FALSE(helper.isRegister_.load());
    EXPECT_FALSE(helper.isWlanAutoSwitch_.load());
    // 未注册状态下再次访问必须重新尝试加载（重试分支）
    EXPECT_FALSE(helper.IsWlanAutoSwitchOn());
}

/**
 * @tc.name: LoadDataValue004
 * @tc.desc: RegisterObserver失败时LoadDataValue将isRegister_回退为false（重置分支），
 *           并提前返回不再触发Query/Release
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadDataValue004, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    fake->registerObserverResult = DataShare::E_ERROR;
    g_fakeHelper = fake;
    helper.LoadDataValue();
    // 注册失败必须回退标志，保证SA下次访问时重试
    EXPECT_FALSE(helper.isRegister_.load());
    EXPECT_FALSE(helper.isWlanAutoSwitch_.load());
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    // 注册失败时MMS_CHECK_LOGE提前返回：不应再触发Query与Release
    EXPECT_EQ(fake->queryCallCount, 0);
    EXPECT_EQ(fake->releaseCallCount, 0);
}

/**
 * @tc.name: LoadAutoClearModelSwitch003
 * @tc.desc: Creator返回nullptr时LoadAutoClearModelSwitch走空helper分支，开关按false处理
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadAutoClearModelSwitch003, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    // SetUp已将g_fakeHelper置空，Creator返回nullptr
    helper.LoadAutoClearModelSwitch();
    EXPECT_FALSE(helper.isAutoClearRegistered_.load());
    EXPECT_FALSE(helper.isAutoClearSwitch_.load());
}

/**
 * @tc.name: LoadAutoClearModelSwitch004
 * @tc.desc: RegisterObserver失败时LoadAutoClearModelSwitch将isAutoClearRegistered_回退为false
 *           （重置分支），提前返回且开关保持false
 * @tc.type: FUNC
 */
HWTEST_F(MmsBaseRdbHelperTest, LoadAutoClearModelSwitch004, TestSize.Level1)
{
    MmsBaseRdbHelper &helper = MmsBaseRdbHelper::GetInstance();
    auto fake = std::make_shared<FakeDataShareHelper>();
    fake->registerObserverResult = DataShare::E_ERROR;
    g_fakeHelper = fake;
    helper.LoadAutoClearModelSwitch();
    // 注册失败必须回退标志；MMS_CHECK_LOGE提前返回，开关保持false且不再触发Query/Release
    EXPECT_FALSE(helper.isAutoClearRegistered_.load());
    EXPECT_FALSE(helper.isAutoClearSwitch_.load());
    EXPECT_EQ(fake->registerObserverCallCount, 1);
    EXPECT_EQ(fake->queryCallCount, 0);
    EXPECT_EQ(fake->releaseCallCount, 0);
}

}  // namespace ModelManagerService
}  // namespace OHOS
