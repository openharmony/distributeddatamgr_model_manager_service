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

#ifndef MMS_CURL_SETUP_GUARD_H
#define MMS_CURL_SETUP_GUARD_H

#include <mutex>

namespace OHOS {
namespace ModelManagerService {
// Serializes the connection setup of the libcurl requests of the program.
//
// The libcurl of the small system (curl_config_liteos_a.h) has neither
// HAVE_GETADDRINFO nor HAVE_GETHOSTBYNAME_R, so it resolves every host name
// with gethostbyname(). In musl that function keeps the block of its result
// in one static pointer for the whole process and frees and allocates the
// block again on every call, without a lock. Two threads that resolve a name
// at the same time therefore free the same block twice or write into a block
// that is free already; the heap is damaged and a later allocation crashes
// (seen as SIGSEGV in malloc when several models are requested at once).
// The standard system resolves with the thread-safe getaddrinfo().
//
// A request takes the guard before curl_easy_perform() and releases it when
// the first bytes of the final response body have arrived (name resolution,
// TCP, TLS and redirects are over by then) or when curl_easy_perform() has
// returned, whichever comes first. Only the connection setup is serialized;
// the transfers of the bodies run in parallel as before.
//
// On the small system all users of libcurl are linked into the one service
// executable, so the mutex is one for the whole process, which is what the
// guard needs. The libcurl of the standard system resolves names with the
// thread-safe getaddrinfo() (curl_config_standard.h) and does not need the
// guard; there the users live in separate shared libraries and each library
// has its own mutex, which is harmless.
class CurlSetupGuard {
public:
    CurlSetupGuard() : lock_(Mutex()) {}

    // Ends the protection early (from the write callback of libcurl, which
    // runs on the thread that took the guard). Calling it again does nothing.
    void Release()
    {
        if (lock_.owns_lock()) {
            lock_.unlock();
        }
    }

    CurlSetupGuard(const CurlSetupGuard &) = delete;
    CurlSetupGuard &operator=(const CurlSetupGuard &) = delete;

private:
    // The function is inline, so the translation units linked together
    // share this one static object.
    static std::mutex &Mutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    std::unique_lock<std::mutex> lock_;
};
}  // namespace ModelManagerService
}  // namespace OHOS

#endif  // MMS_CURL_SETUP_GUARD_H
