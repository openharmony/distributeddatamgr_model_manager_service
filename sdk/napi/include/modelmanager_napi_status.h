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

#ifndef MMS_NAPI_INCLUDE_MODEL_MANAGER_STATUS_H
#define MMS_NAPI_INCLUDE_MODEL_MANAGER_STATUS_H

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "model_download_info.h"
#include "model_status_callback_stub.h"
#include "napi/native_api.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
// Bridge class: implements the C++ status callback stub, and forwards the service callback to
// the TSFN of each JS subscription of the corresponding model via Subscribe manager fan-out.
class NapiModelStatusCallback : public ModelStatusCallbackStub {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override;
};

// Subscription manager: manages napi_ref and TSFN for each (env, modelName, callback);
// registers the singleton bridge with the process-wide ModelStatusDispatcher (shared with the
// ANI track), which owns the service registration refcount.
class NapiSubscriptionManager {
public:
    static NapiSubscriptionManager &GetInstance();

    // Subscribe env/modelName/callback; callback must be napi_function. Returns 0 on success,
    // otherwise a MMSError code (E_INVALID_PARAM/E_INVALID_STATE).
    int32_t Subscribe(napi_env env, const std::string &modelName, napi_value callback);

    // Unsubscribe by modelName (and optionally by callback); when the last subscription of a model
    // is removed, the underlying unregistration is executed. Unsubscribes all when modelName is empty.
    int32_t Unsubscribe(napi_env env, const std::string &modelName, napi_value callback, bool hasCallback);

    // Fan-out event by modelName (invoked by the bridge).
    void Dispatch(const std::string &modelName, int32_t error, const ModelDownloadInfo &info);

    // napi env cleanup hook: release all refs/TSFNs of the given env.
    static void EnvCleanup(void *arg);

private:
    NapiSubscriptionManager() = default;
    ~NapiSubscriptionManager() = default;

    struct Subscription {
        napi_ref ref = nullptr;
        napi_threadsafe_function tsfn = nullptr;
    };
    using EnvSubscriptions = std::map<std::string, std::vector<Subscription>>;
    using ModelSubscriptions = std::map<napi_env, EnvSubscriptions>;

    int32_t SubscribeInner(napi_env env, const std::string &modelName, napi_value callback);
    // Whether the same callback is already subscribed for the model under the env.
    // Must be called WITHOUT mutex_ held (acquires it internally).
    bool HasMatchingSubscription(napi_env env, const std::string &modelName, napi_value callback);
    // Unregister the SA-side bridge. Must be called WITHOUT mutex_ held (synchronous IPC).
    int32_t UnregisterBridge(const std::string &modelName);
    // Remove subscriptions of one model within an env (all when hasCallback is false);
    // append the model to modelsToUnregister when the last subscription of the model is
    // removed, so the caller can unregister the bridge outside mutex_.
    // Must be called with mutex_ held.
    void RemoveMatching(napi_env env, EnvSubscriptions &envSubs, const std::string &model,
        napi_value callback, bool hasCallback, std::vector<std::string> &modelsToUnregister);
    // Remove every model subscription of an env; collect bridge models as above.
    // Must be called with mutex_ held.
    void RemoveAll(napi_env env, EnvSubscriptions &envSubs, std::vector<std::string> &modelsToUnregister);
    // Withdraw a subscription that was recorded ahead of its service registration
    // because that registration failed. Only that record goes: a concurrent
    // unsubscribe may have released it already. Must be called WITHOUT mutex_ held.
    void WithdrawSubscription(napi_env env, const std::string &modelName, const Subscription &subscription);
    void ClearEnv(napi_env env);

    std::mutex mutex_;
    ModelSubscriptions subscriptions_;
};

// Get the singleton bridge callback (shared by all models, forwarded internally by the SDK
// according to modelName).
sptr<NapiModelStatusCallback> GetNapiStatusBridge();
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_NAPI_INCLUDE_MODEL_MANAGER_STATUS_H
