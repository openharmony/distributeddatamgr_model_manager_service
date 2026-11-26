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

#ifndef MMS_LITE_CODEC_H
#define MMS_LITE_CODEC_H

#include <cstdint>

#include "serializer.h"

#include "model_download_info.h"

using OHOS::ModelManagerService::ModelDownloadInfo;
using OHOS::ModelManagerService::ModelStatus;

namespace OHOS {
namespace ModelManagerService {

// Field order must match between writer and reader.
inline bool MmsWriteInfo(IpcIo *io, const ModelDownloadInfo &info)
{
    bool ok = WriteInt32(io, static_cast<int32_t>(info.GetStatus()));
    ok = ok && WriteString(io, info.GetName().c_str());
    ok = ok && WriteString(io, info.GetPath().c_str());
    ok = ok && WriteString(io, info.GetVersion().c_str());
    ok = ok && WriteBool(io, info.IsEnable());
    ok = ok && WriteUint8(io, info.GetProgress());
    ok = ok && WriteUint64(io, info.GetModelSize());
    ok = ok && WriteString(io, info.GetExtParam().c_str());
    return ok;
}

inline bool MmsReadInfo(IpcIo *io, ModelDownloadInfo &info)
{
    int32_t statusInt = 0;
    if (!ReadInt32(io, &statusInt)) {
        return false;
    }

    size_t nameLen = 0;
    size_t pathLen = 0;
    size_t versionLen = 0;
    size_t extLen = 0;
    const char *name = reinterpret_cast<const char *>(ReadString(io, &nameLen));
    const char *path = reinterpret_cast<const char *>(ReadString(io, &pathLen));
    const char *version = reinterpret_cast<const char *>(ReadString(io, &versionLen));
    bool isEnable = false;
    uint8_t progress = 0;
    uint64_t modelSize = 0;
    if (!ReadBool(io, &isEnable) || !ReadUint8(io, &progress) || !ReadUint64(io, &modelSize)) {
        return false;
    }
    const char *extParam = reinterpret_cast<const char *>(ReadString(io, &extLen));
    if (name == nullptr || path == nullptr || version == nullptr || extParam == nullptr) {
        return false;
    }
    std::string nameStr(name, nameLen);
    std::string pathStr(path, pathLen);
    std::string versionStr(version, versionLen);
    std::string extStr(extParam, extLen);
    // Reuse the progress-aware constructor, then fill size/extParam.
    info = ModelDownloadInfo(nameStr, pathStr, versionStr, static_cast<ModelStatus>(statusInt),
                             isEnable, progress);
    info.SetModelSize(modelSize).SetExtParam(extStr);
    return true;
}

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_CODEC_H
