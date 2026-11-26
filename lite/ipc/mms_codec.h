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
#include <string>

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

// Reads one length-prefixed string field; returns false when it is absent.
inline bool MmsReadStdString(IpcIo *io, std::string &value)
{
    size_t len = 0;
    const char *raw = reinterpret_cast<const char *>(ReadString(io, &len));
    if (raw == nullptr) {
        return false;
    }
    value.assign(raw, len);
    return true;
}

// Wire fields of ModelDownloadInfo, in writer order.
struct MmsInfoWire {
    int32_t statusInt = 0;
    std::string name;
    std::string path;
    std::string version;
    bool isEnable = false;
    uint8_t progress = 0;
    uint64_t modelSize = 0;
    std::string extParam;
};

// Reads all wire fields of an info blob in writer order.
inline bool MmsReadInfoWire(IpcIo *io, MmsInfoWire &w)
{
    if (!ReadInt32(io, &w.statusInt) || !MmsReadStdString(io, w.name) || !MmsReadStdString(io, w.path) ||
        !MmsReadStdString(io, w.version) || !ReadBool(io, &w.isEnable) || !ReadUint8(io, &w.progress) ||
        !ReadUint64(io, &w.modelSize) || !MmsReadStdString(io, w.extParam)) {
        return false;
    }
    return true;
}

inline bool MmsReadInfo(IpcIo *io, ModelDownloadInfo &info)
{
    MmsInfoWire w;
    if (!MmsReadInfoWire(io, w)) {
        return false;
    }
    info = ModelDownloadInfo(w.name, w.path, w.version, static_cast<ModelStatus>(w.statusInt),
                             w.isEnable, w.progress);
    info.SetModelSize(w.modelSize).SetExtParam(w.extParam);
    return true;
}

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_LITE_CODEC_H
