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

#ifndef MMS_INNERKITS_INCLUDE_MODEL_RUNTIME_TYPES_H
#define MMS_INNERKITS_INCLUDE_MODEL_RUNTIME_TYPES_H

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "ipc_skeleton.h"
#include "parcel.h"

namespace OHOS {
namespace ModelManagerService {
namespace {
constexpr uint32_t MAX_DEVICE_COUNT = 3;
}
enum class MmsModelPerformanceMode {
    NONE = 0,
    LOW,
    MEDIUM,
    HIGH,
    EXTREME
};

enum class MmsModelExecuteDevice {
    NPU = 0,
    CPU = 1,
    GPU = 2
};

enum class MmsModelBandMode {
    UNSET = 0,
    LOW,
    NORMAL,
    HIGH
};

enum class MmsModelRunMode {
    DATA_COPY = 0,
    DATA_ASHMEM
};

enum class AdapterFrameworkType {
    FRAMEWORK_UNKNOWN = 0,
    FRAMEWORK_CANN_OM,
    FRAMEWORK_CANN_OMC,
    FRAMEWORK_MSL,
};

class MmsModelInput {
public:
    MmsModelInput() = default;

    std::vector<std::vector<uint8_t>> inputData;
    sptr<Ashmem> inputAshmem;
};

class MmsModelOutput {
public:
    MmsModelOutput() = default;

    std::vector<std::vector<float>> outputData;
    sptr<Ashmem> outputAshmem;
};

class MmsModelRuntimeConfig : public Parcelable {
public:
    MmsModelRuntimeConfig() = default;

    bool Marshalling(Parcel& parcel) const
    {
        return parcel.WriteInt32(static_cast<int32_t>(performance_)) &&
               WriteDeviceVector(parcel) &&
               parcel.WriteInt32(static_cast<int32_t>(bandMode_)) && parcel.WriteString(modelFile_);
    }

    static MmsModelRuntimeConfig* Unmarshalling(Parcel& parcel)
    {
        MmsModelRuntimeConfig* config = new (std::nothrow) MmsModelRuntimeConfig();
        if (config == nullptr) {
            return nullptr;
        }

        int32_t perf = 0;
        if (!parcel.ReadInt32(perf)) {
            delete config;
            return nullptr;
        }
        if (perf < static_cast<int32_t>(MmsModelPerformanceMode::NONE) ||
            perf > static_cast<int32_t>(MmsModelPerformanceMode::EXTREME)) {
            delete config;
            return nullptr;
        }
        config->performance_ = static_cast<MmsModelPerformanceMode>(perf);

        if (!config->ReadDeviceVector(parcel)) {
            delete config;
            return nullptr;
        }

        int32_t band = 0;
        if (!parcel.ReadInt32(band)) {
            delete config;
            return nullptr;
        }
        if (band < static_cast<int32_t>(MmsModelBandMode::UNSET) ||
            band > static_cast<int32_t>(MmsModelBandMode::HIGH)) {
            delete config;
            return nullptr;
        }
        config->bandMode_ = static_cast<MmsModelBandMode>(band);
        if (!parcel.ReadString(config->modelFile_)) {
            delete config;
            return nullptr;
        }
        return config;
    }

    MmsModelPerformanceMode performance_ = MmsModelPerformanceMode::MEDIUM;
    std::vector<MmsModelExecuteDevice> devices_ = { MmsModelExecuteDevice::NPU };
    MmsModelBandMode bandMode_ = MmsModelBandMode::NORMAL;
    std::string modelFile_ = "";

private:
    bool WriteDeviceVector(Parcel& parcel) const
    {
        if (!parcel.WriteUint32(static_cast<uint32_t>(devices_.size()))) {
            return false;
        }
        for (const auto& device : devices_) {
            if (!parcel.WriteInt32(static_cast<int32_t>(device))) {
                return false;
            }
        }
        return true;
    }

    bool ReadDeviceVector(Parcel& parcel)
    {
        uint32_t size = 0;
        if (!parcel.ReadUint32(size)) {
            return false;
        }
        if (size > MAX_DEVICE_COUNT) {
            return false;
        }
        devices_.clear();
        for (uint32_t i = 0; i < size; ++i) {
            int32_t deviceInt = 0;
            if (!parcel.ReadInt32(deviceInt)) {
                return false;
            }
            if (deviceInt < static_cast<int32_t>(MmsModelExecuteDevice::NPU) ||
                deviceInt > static_cast<int32_t>(MmsModelExecuteDevice::GPU)) {
                return false;
            }
            devices_.push_back(static_cast<MmsModelExecuteDevice>(deviceInt));
        }
        return true;
    }
};

}  // namespace ModelManagerService
}  // namespace OHOS
#endif  // MMS_INNERKITS_INCLUDE_MODEL_RUNTIME_TYPES_H
