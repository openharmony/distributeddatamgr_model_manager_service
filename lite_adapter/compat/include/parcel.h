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

// Minimal Parcel/Parcelable shim for lite (liteos_a) builds.
// It only lets the shared data-type headers (ModelDownloadInfo,
// MmsModelRuntimeConfig) compile. Cross-process transport on lite uses the
// ipc_single C serializer (see lite_adapter/ipc), not this type.

#ifndef MMS_LITE_PARCEL_H
#define MMS_LITE_PARCEL_H

#include <algorithm>
#include <cstdint>
#include <string>

namespace OHOS {

class Parcelable {
public:
    Parcelable() = default;
    virtual ~Parcelable() = default;
    virtual bool Marshalling(class Parcel &parcel) const = 0;
    static Parcelable *Unmarshalling(class Parcel &parcel)
    {
        (void)parcel;
        return nullptr;
    }
};

class Parcel {
public:
    Parcel() = default;
    ~Parcel() = default;

    bool WriteInt32(int32_t v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadInt32(int32_t &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteUint32(uint32_t v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadUint32(uint32_t &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteUint64(uint64_t v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadUint64(uint64_t &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteInt64(int64_t v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadInt64(int64_t &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteBool(bool v)
    {
        uint8_t b = v ? 1 : 0;
        Append(&b, sizeof(b));
        return true;
    }
    bool ReadBool(bool &v)
    {
        uint8_t b = 0;
        if (!Read(&b, sizeof(b))) {
            return false;
        }
        v = (b != 0);
        return true;
    }

    bool WriteUint8(uint8_t v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadUint8(uint8_t &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteFloat(float v)
    {
        Append(&v, sizeof(v));
        return true;
    }
    bool ReadFloat(float &v)
    {
        return Read(&v, sizeof(v));
    }

    bool WriteString(const std::string &s)
    {
        uint32_t len = static_cast<uint32_t>(s.size());
        Append(&len, sizeof(len));
        if (len > 0) {
            Append(s.data(), len);
        }
        return true;
    }

    bool ReadString(std::string &s)
    {
        uint32_t len = 0;
        if (!Read(&len, sizeof(len))) {
            return false;
        }
        s.assign(len, '\0');
        if (len > 0) {
            if (!Read(&s[0], len)) {
                return false;
            }
        }
        return true;
    }

private:
    void Append(const void *data, size_t len)
    {
        buffer_.append(static_cast<const char *>(data), len);
    }
    bool Read(void *data, size_t len)
    {
        if (pos_ + len > buffer_.size()) {
            return false;
        }
        std::copy(buffer_.begin() + pos_, buffer_.begin() + pos_ + len, static_cast<char *>(data));
        pos_ += len;
        return true;
    }

    std::string buffer_;
    size_t pos_ = 0;
};

} // namespace OHOS

#endif // MMS_LITE_PARCEL_H
