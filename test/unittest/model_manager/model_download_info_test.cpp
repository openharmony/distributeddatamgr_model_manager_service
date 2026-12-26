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

#include <parcel.h>

#include "common.h"
#include "model_download_info.h"

using namespace OHOS;
using namespace OHOS::ModelManagerService;
using namespace testing::ext;

namespace {
HWTEST(ModelDownloadInfoTest, DefaultModelIdIsEmpty, TestSize.Level1)
{
    ModelDownloadInfo info;
    EXPECT_TRUE(info.GetModelId().empty());
}

HWTEST(ModelDownloadInfoTest, SetAndGetModelId, TestSize.Level1)
{
    ModelDownloadInfo info;
    info.SetModelId("model-id-1");
    EXPECT_EQ(info.GetModelId(), "model-id-1");
}

HWTEST(ModelDownloadInfoTest, ParcelRoundTripKeepsModelIdAndExtParam, TestSize.Level1)
{
    ModelDownloadInfo info("modelA");
    info.SetVersion("1.0.0")
        .SetStatus(ModelStatus::READY)
        .SetIsEnabled(true)
        .SetModelSize(1024)
        .SetModelId("model-id-1")
        .SetExtParam("{\"k\":\"v\"}");

    Parcel parcel;
    ASSERT_TRUE(info.Marshalling(parcel));
    parcel.RewindRead(0);

    ModelDownloadInfo *restored = ModelDownloadInfo::Unmarshalling(parcel);
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->GetName(), "modelA");
    EXPECT_EQ(restored->GetModelSize(), 1024U);
    EXPECT_EQ(restored->GetModelId(), "model-id-1");
    EXPECT_EQ(restored->GetExtParam(), "{\"k\":\"v\"}");
    delete restored;
}

HWTEST(ModelDownloadInfoTest, DeletePermissionConstant, TestSize.Level1)
{
    EXPECT_EQ(PERMISSION_MMS_DELETE_MODEL_FILE, "ohos.permission.DELETE_MODEL_FILE");
}

HWTEST(ModelDownloadInfoTest, StatusValues, TestSize.Level1)
{
    EXPECT_EQ(static_cast<int32_t>(ModelStatus::DELETING), 12);
    EXPECT_EQ(static_cast<int32_t>(ModelStatus::DELETE_FAILED), 13);
    EXPECT_EQ(static_cast<int32_t>(ModelStatus::COMPILING), 30);
    EXPECT_EQ(static_cast<int32_t>(ModelStatus::COMPILE_FAILED), 31);
}
}  // namespace
