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

#ifndef MODEL_DOWNLOAD_MANAGER_MOCK_H
#define MODEL_DOWNLOAD_MANAGER_MOCK_H

#include <gmock/gmock.h>
#include <string>
#include <vector>
#include <functional>

#include "mms_error_code.h"
#include "mms_ffrt.h"
#include "i_model_config_manager.h"
#include "i_model_xml_parser.h"
#include "model_download_info.h"
#include "model_runtime_types.h"
#include "model_download_manager.h"

namespace OHOS {
namespace ModelManagerService {

class ModelStatusManagerMock {
public:
    static ModelStatusManagerMock *GetInstance()
    {
        static ModelStatusManagerMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, SetModelStatus, (const std::string &modelName, const ModelStatus &status), (const));
    MOCK_METHOD(ModelStatus, GetModelStatus, (const std::string &modelName), (const));
    MOCK_METHOD(int32_t, InitModelStatus, (), (const));

    static ModelStatusManagerMock *GetMock() { return GetInstance(); }

private:
    ModelStatusManagerMock() = default;
    ~ModelStatusManagerMock() = default;
    ModelStatusManagerMock(const ModelStatusManagerMock &) = delete;
    ModelStatusManagerMock &operator=(const ModelStatusManagerMock &) = delete;
};

class ModelConfigManagerMock : public IModelConfigManager {
public:
    static ModelConfigManagerMock *GetInstance()
    {
        static ModelConfigManagerMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, InitModelConfig, (), (override));
    MOCK_METHOD(int32_t, GetInstallModelConfig,
                (const std::string &modelName, ModelConfig &modelConfig), (override));
    MOCK_METHOD(std::string, GetInstalledModelPath,
                (const std::string &modelName, const std::string &modelFile, ModelConfig &modelConfig), (override));
    MOCK_METHOD(bool, IsModelSupported, (const std::string &modelName, ModelConfig &romConfig), (override));
    MOCK_METHOD(int32_t, FlushModelConfig, (const std::vector<ModelConfig> &modelConfigs, bool isAdd), (override));
    MOCK_METHOD(void, GetAllModelConfig, (std::vector<ModelConfig> &modelConfigs), (override));
    MOCK_METHOD(int32_t, GetModelConfig, (const std::string &modelName, ModelConfig &modelConfig), (override));

    static ModelConfigManagerMock *GetMock() { return GetInstance(); }

private:
    ModelConfigManagerMock() = default;
    ~ModelConfigManagerMock() = default;
    ModelConfigManagerMock(const ModelConfigManagerMock &) = delete;
    ModelConfigManagerMock &operator=(const ModelConfigManagerMock &) = delete;
};

class CommonUtilsMock {
public:
    static CommonUtilsMock *GetInstance()
    {
        static CommonUtilsMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, CheckWlanState, (), (const));

    static CommonUtilsMock *GetMock() { return GetInstance(); }

private:
    CommonUtilsMock() = default;
    ~CommonUtilsMock() = default;
    CommonUtilsMock(const CommonUtilsMock &) = delete;
    CommonUtilsMock &operator=(const CommonUtilsMock &) = delete;
};

class MmsCommonEventManagerMock {
public:
    static MmsCommonEventManagerMock *GetInstance()
    {
        static MmsCommonEventManagerMock instance;
        return &instance;
    }

    MOCK_METHOD(bool, IsScreenOn, (), (const));

    static MmsCommonEventManagerMock *GetMock() { return GetInstance(); }

private:
    MmsCommonEventManagerMock() = default;
    ~MmsCommonEventManagerMock() = default;
    MmsCommonEventManagerMock(const MmsCommonEventManagerMock &) = delete;
    MmsCommonEventManagerMock &operator=(const MmsCommonEventManagerMock &) = delete;
};

class MMSTimerMock {
public:
    static MMSTimerMock *GetInstance()
    {
        static MMSTimerMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, StartTimer, (const std::string &name, int32_t timeoutMs, TimerCallback callback), ());
    MOCK_METHOD(int32_t, CancelTimer, (const std::string &name), ());
    MOCK_METHOD(int32_t, CancelAllTimer, (), ());

    static MMSTimerMock *GetMock() { return GetInstance(); }

private:
    MMSTimerMock() = default;
    ~MMSTimerMock() = default;
    MMSTimerMock(const MMSTimerMock &) = delete;
    MMSTimerMock &operator=(const MMSTimerMock &) = delete;
};

class ModelXmlParserMock : public IModelXmlParser {
public:
    static ModelXmlParserMock *GetInstance()
    {
        static ModelXmlParserMock instance;
        return &instance;
    }

    MOCK_METHOD(int32_t, Parse, (const std::string &xmlPath, ModelXmlConfig &config), (override));

    static ModelXmlParserMock *GetMock() { return GetInstance(); }

private:
    ModelXmlParserMock() = default;
    ~ModelXmlParserMock() = default;
    ModelXmlParserMock(const ModelXmlParserMock &) = delete;
    ModelXmlParserMock &operator=(const ModelXmlParserMock &) = delete;
};

}
}

#endif
