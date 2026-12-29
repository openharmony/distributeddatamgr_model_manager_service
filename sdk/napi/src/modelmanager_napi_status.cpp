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

#include "modelmanager_napi_status.h"

#include <iterator>

#include "mms_client.h"
#include "mms_error_code.h"
#include "mms_logger.h"
#include "model_status_dispatcher.h"
#include "modelmanager_napi_error.h"
#include "modelmanager_napi_js_utils.h"
#include "napi/native_common.h"

namespace OHOS {
namespace ModelManagerService {
namespace ModelManagerNapi {
namespace {
struct TsfnEvent {
    std::string modelName;
    int32_t error;
    ModelDownloadInfo info;
};

// napi_threadsafe_function_call_js signature: (env, js_callback, context, data).
// The event payload is the 4th argument (data); the 3rd is the tsfn context, which is unused here.
void CallJsCallback(napi_env env, napi_value jsCallback, void * /* context */, void *data)
{
    TsfnEvent *event = static_cast<TsfnEvent *>(data);
    if (env == nullptr || jsCallback == nullptr || event == nullptr) {
        delete event;
        return;
    }
    // The tsfn callback runs on a non-JS thread, so a handle scope is required
    // before creating any local handle.
    napi_handle_scope scope = nullptr;
    napi_status scopeStatus = napi_open_handle_scope(env, &scope);
    if (scopeStatus != napi_ok || scope == nullptr) {
        // Closing a null scope is undefined behavior; skip the callback instead.
        MMS_LOGE("napi_open_handle_scope failed, status=%{public}d", scopeStatus);
        delete event;
        return;
    }
    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    napi_value argv[1] = { ConvertModelStatusInfo2Js(env, event->info, event->error) };
    napi_value result = nullptr;
    napi_call_function(env, undefined, jsCallback, 1, argv, &result);
    napi_close_handle_scope(env, scope);
    delete event;
}
} // namespace

int32_t NapiModelStatusCallback::OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info)
{
    MMS_LOGI("OnModelStatusChanged: error=%{public}d, modelName=%{public}s, status=%{public}d",
        error, info.GetName().c_str(), static_cast<int32_t>(info.GetStatus()));
    NapiSubscriptionManager::GetInstance().Dispatch(info.GetName(), error, info);
    return static_cast<int32_t>(MMSError::E_OK);
}

NapiSubscriptionManager &NapiSubscriptionManager::GetInstance()
{
    static NapiSubscriptionManager instance;
    return instance;
}

namespace {
// Whether the service knows the model, installed or not. Any other answer, including
// "model not found" for an unregistered model, is returned to the caller.
int32_t CheckModelRegistered(const std::string &modelName)
{
    ModelDownloadInfo info;
    int32_t ret = MMSClient::GetInstance().GetInstallInfo(modelName, info);
    if (ret == static_cast<int32_t>(MMSError::MANAGE_E_MODEL_NOT_PRE_INSTALL)) {
        return static_cast<int32_t>(MMSError::E_OK);
    }
    return ret;
}

// Compare the JS callback stored in the subscription ref with the given callback value.
bool IsCallbackMatched(napi_env env, napi_ref ref, napi_value callback)
{
    napi_value jsCallback = nullptr;
    napi_get_reference_value(env, ref, &jsCallback);
    bool same = false;
    return napi_strict_equals(env, jsCallback, callback, &same) == napi_ok && same;
}
} // namespace

int32_t NapiSubscriptionManager::Subscribe(napi_env env, const std::string &modelName, napi_value callback)
{
    return SubscribeInner(env, modelName, callback);
}

int32_t NapiSubscriptionManager::SubscribeInner(napi_env env, const std::string &modelName,
    napi_value callback)
{
    // Idempotent registration: the same callback subscribed twice for one model must not
    // receive duplicate events.
    if (HasMatchingSubscription(env, modelName, callback)) {
        MMS_LOGI("Subscribe ignored: duplicate callback, modelName=%{public}s", modelName.c_str());
        return static_cast<int32_t>(MMSError::E_OK);
    }
    // Create the JS-side resources first so that a failure on this path cannot leave a stale
    // SA registration behind (no rollback needed).
    napi_value resourceName = nullptr;
    napi_create_string_utf8(env, "modelManagerStatusChange", NAPI_AUTO_LENGTH, &resourceName);
    napi_threadsafe_function tsfn = nullptr;
    napi_status status = napi_create_threadsafe_function(env, callback, nullptr, resourceName, 0, 1,
        nullptr, nullptr, nullptr, CallJsCallback, &tsfn);
    if (status != napi_ok) {
        MMS_LOGE("Create threadsafe function failed, status=%{public}d", status);
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }
    napi_ref ref = nullptr;
    status = napi_create_reference(env, callback, 1, &ref);
    if (status != napi_ok) {
        MMS_LOGE("Create callback reference failed, status=%{public}d", status);
        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        return static_cast<int32_t>(MMSError::E_INIT_FAILED);
    }

    Subscription subscription;
    subscription.ref = ref;
    subscription.tsfn = tsfn;
    // The subscription is recorded before the service learns about it: the service may
    // push the current status as soon as it is registered, and Dispatch only reaches
    // recorded subscriptions. A registration that fails withdraws the record again.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        subscriptions_[env][modelName].push_back(subscription);
    }

    int32_t ret = ModelStatusDispatcher::GetInstance()->Subscribe(modelName, GetNapiStatusBridge());
    if (ret != static_cast<int32_t>(MMSError::E_OK)) {
        MMS_LOGE("Register status callback failed, modelName=%{public}s, ret=%{public}d",
            modelName.c_str(), ret);
        WithdrawSubscription(env, modelName, subscription);
        napi_delete_reference(env, ref);
        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
        return ret;
    }

    MMS_LOGI("Subscribe success, modelName=%{public}s", modelName.c_str());
    return static_cast<int32_t>(MMSError::E_OK);
}

void NapiSubscriptionManager::WithdrawSubscription(napi_env env, const std::string &modelName,
    const Subscription &subscription)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto envIt = subscriptions_.find(env);
    if (envIt == subscriptions_.end()) {
        return;
    }
    auto modelIt = envIt->second.find(modelName);
    if (modelIt != envIt->second.end()) {
        auto &subs = modelIt->second;
        // The record just added is the last one; compare by identity so an older
        // subscription of the same model is never taken by mistake.
        for (auto it = subs.rbegin(); it != subs.rend(); ++it) {
            if (it->tsfn == subscription.tsfn && it->ref == subscription.ref) {
                subs.erase(std::next(it).base());
                break;
            }
        }
        if (subs.empty()) {
            envIt->second.erase(modelIt);
        }
    }
    if (envIt->second.empty()) {
        subscriptions_.erase(envIt);
    }
}

bool NapiSubscriptionManager::HasMatchingSubscription(napi_env env, const std::string &modelName,
    napi_value callback)
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto envIt = subscriptions_.find(env);
    if (envIt == subscriptions_.end()) {
        return false;
    }
    auto modelIt = envIt->second.find(modelName);
    if (modelIt == envIt->second.end()) {
        return false;
    }
    for (const auto &subscription : modelIt->second) {
        if (IsCallbackMatched(env, subscription.ref, callback)) {
            return true;
        }
    }
    return false;
}

int32_t NapiSubscriptionManager::UnregisterBridge(const std::string &modelName)
{
    return ModelStatusDispatcher::GetInstance()->Unsubscribe(modelName, GetNapiStatusBridge());
}

void NapiSubscriptionManager::RemoveMatching(napi_env env, EnvSubscriptions &envSubs,
    const std::string &model, napi_value callback, bool hasCallback,
    std::vector<std::string> &modelsToUnregister)
{
    auto modelIt = envSubs.find(model);
    if (modelIt == envSubs.end()) {
        return;
    }
    auto &subs = modelIt->second;
    for (auto it = subs.begin(); it != subs.end();) {
        if (hasCallback && !IsCallbackMatched(env, it->ref, callback)) {
            ++it;
            continue;
        }
        napi_delete_reference(env, it->ref);
        napi_release_threadsafe_function(it->tsfn, napi_tsfn_release);
        it = subs.erase(it);
    }
    if (subs.empty()) {
        envSubs.erase(modelIt);
        modelsToUnregister.push_back(model);
    }
}

void NapiSubscriptionManager::RemoveAll(napi_env env, EnvSubscriptions &envSubs,
    std::vector<std::string> &modelsToUnregister)
{
    for (auto &item : envSubs) {
        for (auto &subscription : item.second) {
            napi_delete_reference(env, subscription.ref);
            napi_release_threadsafe_function(subscription.tsfn, napi_tsfn_release);
        }
        modelsToUnregister.push_back(item.first);
    }
    envSubs.clear();
}

int32_t NapiSubscriptionManager::Unsubscribe(napi_env env, const std::string &modelName,
    napi_value callback, bool hasCallback)
{
    std::vector<std::string> modelsToUnregister;
    bool hadSubscription = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto envIt = subscriptions_.find(env);
        if (envIt != subscriptions_.end() && !envIt->second.empty()) {
            if (modelName.empty()) {
                // Off all: remove every model subscription of this env.
                RemoveAll(env, envIt->second, modelsToUnregister);
            } else {
                hadSubscription = envIt->second.count(modelName) > 0;
                RemoveMatching(env, envIt->second, modelName, callback, hasCallback, modelsToUnregister);
            }
            if (envIt->second.empty()) {
                subscriptions_.erase(envIt);
            }
        }
    }
    // Unregister outside mutex_: this is a synchronous cross-process call and must not block
    // Dispatch or other unsubscribes waiting on the lock.
    int32_t result = static_cast<int32_t>(MMSError::E_OK);
    for (const auto &model : modelsToUnregister) {
        int32_t ret = UnregisterBridge(model);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Unregister status callback failed, modelName=%{public}s, ret=%{public}d",
                model.c_str(), ret);
            if (result == static_cast<int32_t>(MMSError::E_OK)) {
                result = ret;
            }
        }
    }
    // This env never subscribed to the model. For a registered model that is a harmless
    // no-op, but an unregistered model must be reported instead of a hollow success; only
    // the service knows which models are registered.
    if (result == static_cast<int32_t>(MMSError::E_OK) && !modelName.empty() && !hadSubscription) {
        result = CheckModelRegistered(modelName);
    }
    return result;
}

void NapiSubscriptionManager::Dispatch(const std::string &modelName, int32_t error,
    const ModelDownloadInfo &info)
{
    // Hold mutex_ across the nonblocking enqueue: a concurrent Unsubscribe can only release the
    // TSFN under the same lock, so the handle is guaranteed valid for the duration of the call.
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto &envItem : subscriptions_) {
        auto modelIt = envItem.second.find(modelName);
        if (modelIt == envItem.second.end()) {
            continue;
        }
        for (const auto &subscription : modelIt->second) {
            TsfnEvent *event = new (std::nothrow) TsfnEvent{ modelName, error, info };
            if (event == nullptr) {
                continue;
            }
            napi_status status = napi_call_threadsafe_function(subscription.tsfn, event,
                napi_tsfn_nonblocking);
            if (status != napi_ok) {
                MMS_LOGE("Call threadsafe function failed, status=%{public}d", status);
                delete event;
            }
        }
    }
}

void NapiSubscriptionManager::ClearEnv(napi_env env)
{
    std::vector<std::string> modelsToUnregister;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto envIt = subscriptions_.find(env);
        if (envIt == subscriptions_.end()) {
            return;
        }
        RemoveAll(env, envIt->second, modelsToUnregister);
        subscriptions_.erase(envIt);
    }
    // Unregister outside mutex_ (synchronous cross-process call).
    for (const auto &model : modelsToUnregister) {
        int32_t ret = UnregisterBridge(model);
        if (ret != static_cast<int32_t>(MMSError::E_OK)) {
            MMS_LOGE("Unregister status callback on env cleanup failed, modelName=%{public}s",
                model.c_str());
        }
    }
}

void NapiSubscriptionManager::EnvCleanup(void *arg)
{
    napi_env env = static_cast<napi_env>(arg);
    MMS_LOGI("Env cleanup for status subscriptions");
    NapiSubscriptionManager::GetInstance().ClearEnv(env);
}

sptr<NapiModelStatusCallback> GetNapiStatusBridge()
{
    static sptr<NapiModelStatusCallback> bridge = sptr<NapiModelStatusCallback>::MakeSptr();
    return bridge;
}
} // namespace ModelManagerNapi
} // namespace ModelManagerService
} // namespace OHOS
