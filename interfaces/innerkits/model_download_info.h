/*
 * Copyright (c) 2025-2026 Huawei Device Co., Ltd.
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

#ifndef MMS_INNERKITS_INCLUDE_MODEL_DOWNLOAD_INFO_H
#define MMS_INNERKITS_INCLUDE_MODEL_DOWNLOAD_INFO_H

#include <string>
#include <vector>

#include <parcel.h>
#include "mms_logger.h"

namespace OHOS {
namespace ModelManagerService {

enum class ModelStatus {
    UNKNOWN = 0,
    // Deployment Status
    READY,
    UNDOWNLOADED,
    DOWNLOADING,
    DOWNLOAD_FAILED,
    DOWNLOAD_PAUSED,
    NEED_UPDATE,
    COPYING,
    COPY_FAILED,
    INSTALLING,
    INSTALL_FAILED,
    WAITING_AUTH,
    PAUSED,
    CANCELED,
    INSTALLED,

    // Runtime Status
    UNLOADED = 100,
    LOADING,
    LOADED,
    RUNNING,
    UNLOADING,
};

enum class NetworkType {
    NETWORK_WIFI = 0,
    NETWORK_CELLULAR_AND_WIFI = 1,
    NETWORK_ANY = 2,
};

enum class UpdateType {
    PLUGIN = 0,
    CLOUD_ROM = 1,
};

enum class DownloadAuthResult : int32_t {
    DENIED = 0,
    AUTHORIZED = 1,
};

enum class ScreenControl { SCREEN_OFF_ONLY = 0, SCREEN_ON_ONLY, SCREEN_BOTH };

class ModelDownloadInfo : public Parcelable {
public:
    ModelDownloadInfo()
        : name_(),
          path_(),
          version_(),
          status_(ModelStatus::UNKNOWN),
          isEnabled_(false),
          progress_(0),
          network_(NetworkType::NETWORK_WIFI),
          screen_(ScreenControl::SCREEN_OFF_ONLY),
          modelSize_(0)
    {
    }
    ModelDownloadInfo(const std::string &name, const std::string &path, const std::string &version, ModelStatus status,
              bool isEnable, uint8_t progress_)
        : name_(name),
          path_(path),
          version_(version),
          status_(status),
          isEnabled_(isEnable),
          progress_(progress_),
          network_(NetworkType::NETWORK_WIFI),
          screen_(ScreenControl::SCREEN_OFF_ONLY),
          modelSize_(0)
    {
    }

    ModelDownloadInfo(const std::string &name)
        : name_(name),
          path_(),
          version_(),
          status_(ModelStatus::UNKNOWN),
          isEnabled_(false),
          progress_(0),
          network_(NetworkType::NETWORK_WIFI),
          screen_(ScreenControl::SCREEN_OFF_ONLY),
          modelSize_(0)
    {
    }

    const std::string &GetName() const
    {
        return name_;
    }

    const std::string &GetPath() const
    {
        return path_;
    }

    const std::string &GetVersion() const
    {
        return version_;
    }

    ModelStatus GetStatus() const
    {
        return status_;
    }

    bool IsEnable() const
    {
        return isEnabled_;
    }

    uint8_t GetProgress() const
    {
        return progress_;
    }

    NetworkType GetNetworkType() const
    {
        return network_;
    }

    ScreenControl GetScreenControl() const
    {
        return screen_;
    }

    uint32_t GetModelSize() const
    {
        return modelSize_;
    }

    ModelDownloadInfo &SetName(const std::string &name)
    {
        name_ = name;
        return *this;
    }

    ModelDownloadInfo &SetPath(const std::string &path)
    {
        path_ = path;
        return *this;
    }

    ModelDownloadInfo &SetVersion(const std::string &version)
    {
        version_ = version;
        return *this;
    }

    ModelDownloadInfo &SetStatus(ModelStatus status)
    {
        status_ = status;
        return *this;
    }

    ModelDownloadInfo &SetIsEnabled(bool isEnabled)
    {
        isEnabled_ = isEnabled;
        return *this;
    }

    ModelDownloadInfo &SetNetworkType(NetworkType type)
    {
        network_ = type;
        return *this;
    }

    ModelDownloadInfo &SetScreenControl(ScreenControl control)
    {
        screen_ = control;
        return *this;
    }

    ModelDownloadInfo &SetModelSize(uint32_t modelSize)
    {
        modelSize_ = modelSize;
        return *this;
    }

    bool Marshalling(Parcel &parcel) const
    {
        return parcel.WriteInt32(static_cast<int32_t>(status_)) && parcel.WriteString(name_) &&
               parcel.WriteString(path_) && parcel.WriteString(version_) && parcel.WriteBool(isEnabled_) &&
               parcel.WriteUint8(progress_) && parcel.WriteInt32(static_cast<int32_t>(network_)) &&
               parcel.WriteInt32(static_cast<int32_t>(screen_)) && parcel.WriteUint32(modelSize_);
    }

    static ModelDownloadInfo *Unmarshalling(Parcel &parcel)
    {
        ModelDownloadInfo *modelInfo = new (std::nothrow) ModelDownloadInfo();
        if (modelInfo && !modelInfo->ReadFromParcel(parcel)) {
            MMS_LOGE("Read from parcel failed");
            delete modelInfo;
            modelInfo = nullptr;
        }
        return modelInfo;
    }

    bool ReadFromParcel(Parcel &parcel)
    {
        int32_t statusInt = 0;
        if (!parcel.ReadInt32(statusInt)) {
            MMS_LOGE("Read status from parcel failed");
            return false;
        }

        if (statusInt < static_cast<int32_t>(ModelStatus::UNKNOWN) ||
            statusInt > static_cast<int32_t>(ModelStatus::WAITING_AUTH)) {
            // For backward compatibility, accept legacy status values up to WAITING_AUTH
            // New status values PAUSED/CANCELED/INSTALLED are also valid
            if (statusInt != static_cast<int32_t>(ModelStatus::PAUSED) &&
                statusInt != static_cast<int32_t>(ModelStatus::CANCELED) &&
                statusInt != static_cast<int32_t>(ModelStatus::INSTALLED)) {
                MMS_LOGE("Invalid status from parcel");
                return false;
            }
        }
        status_ = static_cast<ModelStatus>(statusInt);

        if (!parcel.ReadString(name_) || !parcel.ReadString(path_) || !parcel.ReadString(version_) ||
            !parcel.ReadBool(isEnabled_) || !parcel.ReadUint8(progress_)) {
            MMS_LOGE("Invalid base model info from parcel");
            return false;
        }

        int32_t networkInt = 0;
        if (!parcel.ReadInt32(networkInt)) {
            MMS_LOGE("Read network from parcel failed");
            return false;
        }
        if (networkInt < static_cast<int32_t>(NetworkType::NETWORK_WIFI) ||
            networkInt > static_cast<int32_t>(NetworkType::NETWORK_ANY)) {
            MMS_LOGE("Invalid network from parcel");
            return false;
        }
        network_ = static_cast<NetworkType>(networkInt);

        int32_t screenInt = 0;
        if (!parcel.ReadInt32(screenInt)) {
            MMS_LOGE("Read screen from parcel failed");
            return false;
        }
        if (screenInt < static_cast<int32_t>(ScreenControl::SCREEN_OFF_ONLY) ||
            screenInt > static_cast<int32_t>(ScreenControl::SCREEN_BOTH)) {
            MMS_LOGE("Invalid screen from parcel");
            return false;
        }
        screen_ = static_cast<ScreenControl>(screenInt);

        if (!parcel.ReadUint32(modelSize_)) {
            MMS_LOGE("Read modelSize from parcel failed");
            return false;
        }
        return true;
    }

private:
    std::string name_;
    std::string path_;
    std::string version_;
    ModelStatus status_;
    bool isEnabled_;
    uint8_t progress_;
    NetworkType network_;
    ScreenControl screen_;
    uint32_t modelSize_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_INNERKITS_INCLUDE_MODEL_DOWNLOAD_INFO_H