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
    // Cleanup Status
    DELETING = 12,
    DELETE_FAILED = 13,
    // Compile Status
    COMPILING = 30,
    COMPILE_FAILED = 31,
};

enum class DownloadAuthResult : int32_t {
    DENIED = 0,
    AUTHORIZED = 1,
    // WLAN-only authorized download: ignores the WLAN auto-download switch.
    AUTHORIZED_WLAN = 2,
};

inline bool IsValidDownloadAuthResult(int32_t authResult)
{
    return authResult == static_cast<int32_t>(DownloadAuthResult::DENIED) ||
           authResult == static_cast<int32_t>(DownloadAuthResult::AUTHORIZED) ||
           authResult == static_cast<int32_t>(DownloadAuthResult::AUTHORIZED_WLAN);
}

class ModelDownloadInfo : public Parcelable {
public:
    ModelDownloadInfo()
        : name_(),
          path_(),
          version_(),
          status_(ModelStatus::UNKNOWN),
          isEnabled_(false),
          progress_(0),
          modelSize_(0),
          modelId_(),
          extParam_()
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
          modelSize_(0),
          modelId_(),
          extParam_()
    {
    }

    ModelDownloadInfo(const std::string &name)
        : name_(name),
          path_(),
          version_(),
          status_(ModelStatus::UNKNOWN),
          isEnabled_(false),
          progress_(0),
          modelSize_(0),
          modelId_(),
          extParam_()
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

    uint64_t GetModelSize() const
    {
        return modelSize_;
    }

    const std::string &GetModelId() const
    {
        return modelId_;
    }

    const std::string &GetExtParam() const
    {
        return extParam_;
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

    ModelDownloadInfo &SetModelSize(uint64_t modelSize)
    {
        modelSize_ = modelSize;
        return *this;
    }

    ModelDownloadInfo &SetModelId(const std::string &modelId)
    {
        modelId_ = modelId;
        return *this;
    }

    ModelDownloadInfo &SetExtParam(const std::string &extParam)
    {
        extParam_ = extParam;
        return *this;
    }

    bool Marshalling(Parcel &parcel) const
    {
        return parcel.WriteInt32(static_cast<int32_t>(status_)) && parcel.WriteString(name_) &&
               parcel.WriteString(path_) && parcel.WriteString(version_) && parcel.WriteBool(isEnabled_) &&
               parcel.WriteUint8(progress_) && parcel.WriteUint64(modelSize_) &&
               parcel.WriteString(modelId_) && parcel.WriteString(extParam_);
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

        bool deploymentStatus = statusInt >= static_cast<int32_t>(ModelStatus::UNKNOWN) &&
            statusInt <= static_cast<int32_t>(ModelStatus::DELETE_FAILED);
        bool compileStatus = statusInt >= static_cast<int32_t>(ModelStatus::COMPILING) &&
            statusInt <= static_cast<int32_t>(ModelStatus::COMPILE_FAILED);
        if (!deploymentStatus && !compileStatus) {
            MMS_LOGE("Invalid status from parcel");
            return false;
        }
        status_ = static_cast<ModelStatus>(statusInt);

        if (!parcel.ReadString(name_) || !parcel.ReadString(path_) || !parcel.ReadString(version_) ||
            !parcel.ReadBool(isEnabled_) || !parcel.ReadUint8(progress_)) {
            MMS_LOGE("Invalid base model info from parcel");
            return false;
        }

        if (!parcel.ReadUint64(modelSize_)) {
            MMS_LOGE("Read modelSize from parcel failed");
            return false;
        }

        if (!parcel.ReadString(modelId_)) {
            MMS_LOGW("Read modelId from parcel failed");
            modelId_.clear();
        }

        if (!parcel.ReadString(extParam_)) {
            MMS_LOGW("Read extParam from parcel failed");
            extParam_.clear();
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
    uint64_t modelSize_;
    std::string modelId_;
    std::string extParam_;
};

}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_INNERKITS_INCLUDE_MODEL_DOWNLOAD_INFO_H