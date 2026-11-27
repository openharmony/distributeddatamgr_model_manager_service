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

// Minimal RefBase/sptr/wptr shim for lite (liteos_a) builds of mms.
// The small system has no standard c_utils RefBase; provide a tiny
// intrusive smart pointer sufficient for the data/IPC type headers.

#ifndef MMS_LITE_REFBASE_H
#define MMS_LITE_REFBASE_H

#include <atomic>
#include <cstddef>
#include <utility>

namespace OHOS {

class RefBase {
public:
    RefBase() : refs_(0) {}
    virtual ~RefBase() = default;

    inline void IncStrongRef(const void * = nullptr) const
    {
        refs_.fetch_add(1, std::memory_order_relaxed);
    }

    inline void DecStrongRef(const void * = nullptr) const
    {
        if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete this;
        }
    }

    inline int32_t GetSptrRefCount() const
    {
        return refs_.load(std::memory_order_relaxed);
    }

private:
    mutable std::atomic<int32_t> refs_;
};

template <typename T>
class wptr;

template <typename T>
class sptr {
public:
    inline sptr() : ptr_(nullptr) {}
    inline sptr(T *p) : ptr_(p)
    {
        if (ptr_ != nullptr) {
            ptr_->IncStrongRef(this);
        }
    }

    inline sptr(const sptr<T> &other) : ptr_(other.ptr_)
    {
        if (ptr_ != nullptr) {
            ptr_->IncStrongRef(this);
        }
    }

    template <typename U>
    inline sptr(const sptr<U> &other) : ptr_(other.GetRefPtr())
    {
        if (ptr_ != nullptr) {
            ptr_->IncStrongRef(this);
        }
    }

    inline sptr(sptr<T> &&other) noexcept : ptr_(other.ptr_)
    {
        other.ptr_ = nullptr;
    }

    inline ~sptr()
    {
        if (ptr_ != nullptr) {
            ptr_->DecStrongRef(this);
        }
    }

    inline sptr<T> &operator=(T *other)
    {
        if (other != nullptr) {
            other->IncStrongRef(this);
        }
        if (ptr_ != nullptr) {
            ptr_->DecStrongRef(this);
        }
        ptr_ = other;
        return *this;
    }

    inline sptr<T> &operator=(const sptr<T> &other)
    {
        if (other.ptr_ != nullptr) {
            other.ptr_->IncStrongRef(this);
        }
        if (ptr_ != nullptr) {
            ptr_->DecStrongRef(this);
        }
        ptr_ = other.ptr_;
        return *this;
    }

    inline sptr<T> &operator=(sptr<T> &&other) noexcept
    {
        if (this != &other) {
            if (ptr_ != nullptr) {
                ptr_->DecStrongRef(this);
            }
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    inline T *GetRefPtr() const
    {
        return ptr_;
    }

    inline T &operator*() const
    {
        return *ptr_;
    }

    inline T *operator->() const
    {
        return ptr_;
    }

    inline explicit operator bool() const
    {
        return ptr_ != nullptr;
    }

    inline bool operator==(const sptr<T> &other) const
    {
        return ptr_ == other.ptr_;
    }

    inline bool operator!=(const sptr<T> &other) const
    {
        return ptr_ != other.ptr_;
    }

    inline bool operator==(const T *other) const
    {
        return ptr_ == other;
    }

    inline bool operator!=(const T *other) const
    {
        return ptr_ != other;
    }

    inline void force_clear(T *p = nullptr)
    {
        if (ptr_ != nullptr) {
            ptr_->DecStrongRef(this);
        }
        ptr_ = p;
    }

private:
    friend class wptr<T>;
    T *ptr_;
};

template <typename T>
class wptr {
public:
    inline wptr() : ptr_(nullptr) {}
    inline wptr(const sptr<T> &other) : ptr_(other.GetRefPtr()) {}
    inline wptr(T *p) : ptr_(p) {}

    inline T *GetRefPtr() const
    {
        return ptr_;
    }

    inline T *operator->() const
    {
        return ptr_;
    }

    inline explicit operator bool() const
    {
        return ptr_ != nullptr;
    }

    inline bool operator==(const wptr<T> &other) const
    {
        return ptr_ == other.ptr_;
    }

private:
    T *ptr_;
};

template <typename T, typename... Args>
inline sptr<T> sptr_make(Args &&... args)
{
    return sptr<T>(new T(std::forward<Args>(args)...));
}

} // namespace OHOS

#endif // MMS_LITE_REFBASE_H
