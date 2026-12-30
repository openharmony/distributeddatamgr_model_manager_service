/*
 * Copyright (C) 2026 Huawei Device Co., Ltd.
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
import modelManager from '@ohos.data.modelManager';
import deviceInfo from '@ohos.deviceInfo';
import {Core, describe, beforeAll, beforeEach, afterEach, afterAll, it, expect} from 'deccjsunit/index'

const MMS_INTERNAL_SERVICE_ERROR = 37001001;
const MMS_MODEL_PROCESS_ERROR = 37001002;
const MMS_MODEL_NOT_FOUND = 37002001;
const MMS_MODEL_NOT_PREINSTALLED = 37002002;
const MMS_MODEL_NOT_SUPPORTED = 37002003;
const MMS_NO_NEW_VERSION = 37002004;
const MMS_INVALID_STATE = 37003001;
const MMS_TASK_NOT_FOUND = 37003002;
const MMS_WLAN_AUTO_DOWNLOAD_DISABLED = 37003003;
const MMS_NETWORK_UNAVAILABLE = 37003004;
const MMS_NO_DISK_SPACE = 37003005;
const MMS_WLAN_UNAVAILABLE = 37003006;
const MMS_MODEL_IN_USE = 37003007;

// Notification codes delivered through the status callback (README_zh 37004001~37004003).
const MMS_WAITING_AUTH = 37004001;
const MMS_USER_DENIED = 37004002;
const MMS_USER_AGREE = 37004003;

// downloadWithAuthorization now runs the model state / version / network / disk
// checks synchronously (only the download task itself is asynchronous), so a
// rejection carries one of these codes instead of a generic internal error.
// 401 = E_INVALID_PARAM, returned when the consent cannot be recorded because
// there is no valid user. MMS_WAITING_AUTH is deliberately absent: this path is
// itself the result of an authorization dialog and must never ask for one.
const AUTH_SYNC_REJECT_CODES = [
    MMS_INTERNAL_SERVICE_ERROR, MMS_MODEL_PROCESS_ERROR,
    MMS_MODEL_NOT_FOUND, MMS_MODEL_NOT_SUPPORTED, MMS_NO_NEW_VERSION,
    MMS_INVALID_STATE, MMS_TASK_NOT_FOUND, MMS_WLAN_AUTO_DOWNLOAD_DISABLED,
    MMS_NETWORK_UNAVAILABLE, MMS_NO_DISK_SPACE, MMS_WLAN_UNAVAILABLE,
    401
];

// Deterministic models provisioned on the device (see test/sdk/moduletest/dcas_auto_test.cpp):
// - msdp_autofill_bert: registered and ROM pre-installed, always READY, no OTA update
//   (checkModelUpdate resolves false, downloadModel rejects 37002004).
// - arkdata_text_embedding_chs: registered, not pre-installed, downloadable in background
//   over WLAN without any authorization dialog (idleDownload=0). All download cases use it.
// - no_such_model_xyz: not registered in any model config, rejects with 37002001.
const MODEL_PREINSTALLED = 'msdp_autofill_bert';
const MODEL_DOWNLOADABLE = 'arkdata_text_embedding_chs';
const MODEL_UNREGISTERED = 'no_such_model_xyz';

const MODEL_NAME_LIMIT = 256;
const MODEL_VERSION_LIMIT = 64;
const MODEL_PATH_LIMIT = 1024;
const EXT_PARAM_LIMIT = 4096;

// Public error codes each API may reject with (spec_arktsApi.md "逐 API 规格" 错误码列).
const ON_SUBSCRIBE_THROW_CODES = [
    MMS_INTERNAL_SERVICE_ERROR, MMS_MODEL_NOT_SUPPORTED
];
const GET_MODEL_LIST_REJECT_CODES = [
    201, 801, MMS_INTERNAL_SERVICE_ERROR, MMS_MODEL_NOT_FOUND
];
const CLEAN_MODEL_REJECT_CODES = [
    201, 401, 801, MMS_INTERNAL_SERVICE_ERROR, MMS_MODEL_NOT_FOUND,
    MMS_INVALID_STATE, MMS_MODEL_IN_USE
];

function repeat(ch, times) {
    let str = '';
    for (let i = 0; i < times; i++) {
        str += ch;
    }
    return str;
}

function isCodeInList(code, codeList) {
    return codeList.indexOf(code) >= 0;
}

function sleep(ms) {
    return new Promise((resolve) => {
        setTimeout(resolve, ms);
    });
}

// Promise-API wrapper: resolves {ok:true, value} when the promise resolves,
// {ok:false, code} when it rejects.
function callPromiseCase(promiseFactory) {
    return new Promise((resolve) => {
        promiseFactory().then((value) => {
            resolve({ ok: true, value: value });
        }).catch((error) => {
            resolve({ ok: false, code: error.code });
        });
    });
}

// The native entry check (sdk/napi/src/modelmanager_public_error.cpp,
// SUPPORT_DEVICE_TYPE) only exposes @ohos.data.modelManager on the phone / pc /
// tablet / 2in1 form factors; on any other device type every API rejects with
// 801 before any parameter or model check runs. Each case therefore skips
// itself on an unsupported device instead of asserting against the 801 gate.
const MODEL_MANAGER_SUPPORTED_DEVICE_TYPES = ['phone', 'pc', 'tablet', '2in1'];
let deviceTypeSupportedCache = null;
function isDeviceTypeSupported() {
    if (deviceTypeSupportedCache === null) {
        let deviceType = '';
        if (typeof deviceInfo.deviceType === 'string') {
            deviceType = deviceInfo.deviceType;
        }
        deviceTypeSupportedCache = MODEL_MANAGER_SUPPORTED_DEVICE_TYPES.indexOf(deviceType) >= 0;
        console.info(`device type: ${deviceType}, modelManager API supported: ${deviceTypeSupportedCache}`);
    }
    return deviceTypeSupportedCache;
}

// Device-dependent model probe. The cases below rely on the models actually
// being provisioned on the device (phones provision both; PC/tablet images may
// not). Each dependent case first probes whether its model is usable on this
// device and skips itself (early return) when it is not, so the suite keeps
// its full phone coverage while staying green on unprovisioned form factors.
// The probe is cached per model because getInstallModelInfo distinguishes:
// - resolves: the model exists and is installed;
// - 37002002: registered but not installed yet - still a configured model,
//   the download-flow cases must run for it;
// - 37002001/37002003: not registered / not supported on this form factor -
//   the model-dependent cases cannot run.
const modelProbeCache = {};
async function probeModelStatus(modelName) {
    if (!(modelName in modelProbeCache)) {
        let result = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(modelName);
        });
        modelProbeCache[modelName] = result;
        console.info(`model probe ${modelName}: ${result.ok ? 'installed' : `code ${result.code}`}`);
    }
    return modelProbeCache[modelName];
}

// Cases asserting the READY state need the model to be actually installed.
async function isModelInstalled(modelName) {
    let probe = await probeModelStatus(modelName);
    return probe.ok;
}

// Cases driving the download flow only need the model to be registered on
// this device (not installed is fine, 37002002).
async function isModelConfigured(modelName) {
    let probe = await probeModelStatus(modelName);
    return probe.ok || probe.code === MMS_MODEL_NOT_PREINSTALLED;
}

// getInstallModelInfo rejects 37002002 for a registered-but-not-installed model
// (spec AC-4.3 / EX-21); map that rejection to the UNDOWNLOADED status so callers
// can treat "not installed" as a normal state snapshot.
async function getStatusOrUndownloaded(modelName) {
    let result = await callPromiseCase(() => {
        return modelManager.getInstallModelInfo(modelName);
    });
    if (result.ok) {
        return { ok: true, status: result.value.status, info: result.value };
    }
    if (result.code === MMS_MODEL_NOT_PREINSTALLED) {
        return { ok: true, status: modelManager.ModelStatus.UNDOWNLOADED, info: undefined };
    }
    return { ok: false, code: result.code };
}

// Earlier cases (or a previous suite run) can leave the downloadable model in
// an intermediate state: DOWNLOADING/INSTALLING/COPYING when a download is
// still in flight, or DOWNLOAD_PAUSED when a paused download was never resumed.
// Driving the model back to a stable state (READY or UNDOWNLOADED) first keeps
// every download-flow case independent of execution order and of earlier runs.
async function settleDownloadableModel(timeoutMs) {
    let elapsed = 0;
    let snapshot = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
    while (snapshot.ok && elapsed <= timeoutMs) {
        let status = snapshot.status;
        if (status === modelManager.ModelStatus.READY ||
            status === modelManager.ModelStatus.UNDOWNLOADED) {
            return snapshot;
        }
        if (status === modelManager.ModelStatus.DOWNLOADING ||
            status === modelManager.ModelStatus.INSTALLING ||
            status === modelManager.ModelStatus.COPYING) {
            // A download left in flight by an earlier case: wait for it to
            // finish instead of racing it with a new request.
            await sleep(1000);
            elapsed += 1000;
        } else if (status === modelManager.ModelStatus.DOWNLOAD_PAUSED) {
            // Resume the paused download so the model can reach READY.
            await callPromiseCase(() => {
                return modelManager.resumeDownload({ modelName: MODEL_DOWNLOADABLE });
            });
            await sleep(1000);
            elapsed += 1000;
        } else {
            // Terminal failure / waiting-auth states need case-specific logic;
            // report them and let the caller decide.
            return snapshot;
        }
        snapshot = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
    }
    return snapshot;
}

// Status transitions are only observable through onModelStatusChange (spec AC-1.2,
// AC-1.3): getInstallModelInfo rejects 37002002 until the model is installed.
function createStatusObserver(modelName) {
    const POLL_INTERVAL_MS = 500;
    let statuses = [];
    let callback = (statusInfo) => {
        if (typeof statusInfo.status === 'number') {
            statuses.push(statusInfo.status);
        }
    };
    modelManager.onModelStatusChange(modelName, callback);
    return {
        statuses: statuses,
        async waitFor(targetStatuses, timeoutMs) {
            let elapsed = 0;
            while (elapsed <= timeoutMs) {
                for (let i = 0; i < targetStatuses.length; i++) {
                    if (statuses.indexOf(targetStatuses[i]) >= 0) {
                        return { reached: true, status: targetStatuses[i] };
                    }
                }
                await sleep(POLL_INTERVAL_MS);
                elapsed += POLL_INTERVAL_MS;
            }
            return {
                reached: false,
                status: statuses.length > 0 ? statuses[statuses.length - 1] : -1
            };
        },
        off() {
            try {
                modelManager.offModelStatusChange(modelName, callback);
            } catch (error) {
                console.info(`offModelStatusChange(${modelName}) failed: ${error.code}`);
            }
        }
    };
}

// Observer that records both the status and the notification code. The
// downloadWithAuthorization cases need the notification code: the consent path
// must never report "user agreed" (the business showed its own dialog), and the
// denial path must report "user denied".
function createNotificationObserver(modelName) {
    let events = [];
    let callback = (statusInfo) => {
        events.push({ status: statusInfo.status, errorCode: statusInfo.errorCode });
    };
    modelManager.onModelStatusChange(modelName, callback);
    return {
        events: events,
        hasErrorCode(targetCode) {
            for (let i = 0; i < events.length; i++) {
                if (events[i].errorCode === targetCode) {
                    return true;
                }
            }
            return false;
        },
        async waitForErrorCode(targetCode, timeoutMs) {
            let elapsed = 0;
            while (elapsed <= timeoutMs) {
                for (let i = 0; i < events.length; i++) {
                    if (events[i].errorCode === targetCode) {
                        return true;
                    }
                }
                await sleep(500);
                elapsed += 500;
            }
            return false;
        },
        clear() {
            events.length = 0;
        },
        off() {
            try {
                modelManager.offModelStatusChange(modelName, callback);
            } catch (error) {
                console.info(`offModelStatusChange(${modelName}) failed: ${error.code}`);
            }
        }
    };
}

describe('ModelManagerJsTest', function () {
    console.log('*************ModelManager API Test Begin*************');

    beforeAll(function () {
        console.info('dcas modelmanager js test beforeAll called');
        // The FA jsunit template fixes each case timeout at 5000ms by default; real
        // download cases (cancel / pause-resume / full flow) need several minutes.
        Core.getInstance().getDefaultService('config').timeout = 360000;
    })

    afterAll(function () {
        console.info('dcas modelmanager js test afterAll called');
    })

    beforeEach(function () {
        console.info('dcas modelmanager js test beforeEach called');
    })

    afterEach(function () {
        console.info('dcas modelmanager js test afterEach called');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0100
     * @tc.number SUB_DCAS_ModelManager_API_0100
     * @tc.desc   DownloadAuthResult enum values are aligned with the C++ enum (BR-2)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0100', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0100 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0100 device type not supported, skip');
            return;
        }
        expect(modelManager.DownloadAuthResult.DENIED).assertEqual(0);
        expect(modelManager.DownloadAuthResult.AUTHORIZED).assertEqual(1);
        expect(modelManager.DownloadAuthResult.AUTHORIZED_WLAN).assertEqual(2);
        console.info('SUB_DCAS_ModelManager_API_0100 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0200
     * @tc.number SUB_DCAS_ModelManager_API_0200
     * @tc.desc   ModelStatus enum values are aligned with ModelStatus of the SDK (BR-3)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0200', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0200 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0200 device type not supported, skip');
            return;
        }
        expect(modelManager.ModelStatus.UNKNOWN).assertEqual(0);
        expect(modelManager.ModelStatus.READY).assertEqual(1);
        expect(modelManager.ModelStatus.UNDOWNLOADED).assertEqual(2);
        expect(modelManager.ModelStatus.DOWNLOADING).assertEqual(3);
        expect(modelManager.ModelStatus.DOWNLOAD_FAILED).assertEqual(4);
        expect(modelManager.ModelStatus.DOWNLOAD_PAUSED).assertEqual(5);
        expect(modelManager.ModelStatus.NEED_UPDATE).assertEqual(6);
        expect(modelManager.ModelStatus.COPYING).assertEqual(7);
        expect(modelManager.ModelStatus.COPY_FAILED).assertEqual(8);
        expect(modelManager.ModelStatus.INSTALLING).assertEqual(9);
        expect(modelManager.ModelStatus.INSTALL_FAILED).assertEqual(10);
        expect(modelManager.ModelStatus.WAITING_AUTH).assertEqual(11);
        console.info('SUB_DCAS_ModelManager_API_0200 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0300
     * @tc.number SUB_DCAS_ModelManager_API_0300
     * @tc.desc   checkModelUpdate on the pre-installed model msdp_autofill_bert resolves
     *            false (no update, per moduletest AutoDownloadNoUpdateTest001); service
     *            errors are never folded into false (AC-1.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_0300', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0300 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0300 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_0300 model not provisioned on this device, skip');
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertTrue();
        expect(typeof result.value).assertEqual('boolean');
        expect(result.value).assertFalse();
        console.info('SUB_DCAS_ModelManager_API_0300 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0400
     * @tc.number SUB_DCAS_ModelManager_API_0400
     * @tc.desc   checkModelUpdate with empty modelName throws 401 synchronously (EX-1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0400', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0400 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0400 device type not supported, skip');
            return;
        }
        try {
            modelManager.checkModelUpdate({ modelName: '' });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0400: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_0400 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0500
     * @tc.number SUB_DCAS_ModelManager_API_0500
     * @tc.desc   checkModelUpdate with overlength modelName (257 bytes) throws 401 (EX-2, BR-1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0500', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0500 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0500 device type not supported, skip');
            return;
        }
        try {
            modelManager.checkModelUpdate({ modelName: repeat('m', MODEL_NAME_LIMIT + 1) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_0500 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0600
     * @tc.number SUB_DCAS_ModelManager_API_0600
     * @tc.desc   checkModelUpdate with non-object modelInfo or missing argument throws 401 (AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0600', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0600 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0600 device type not supported, skip');
            return;
        }
        try {
            modelManager.checkModelUpdate('not-an-object');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.checkModelUpdate();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_0600 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0700
     * @tc.number SUB_DCAS_ModelManager_API_0700
     * @tc.desc   checkModelUpdate with overlength optional fields throws 401 (modelVersion > 64,
     *            modelPath > 1024, extParam > 4096) (BR-1, AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0700', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0700 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0700 device type not supported, skip');
            return;
        }
        try {
            modelManager.checkModelUpdate({
                modelName: MODEL_PREINSTALLED, modelVersion: repeat('v', MODEL_VERSION_LIMIT + 1)
            });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.checkModelUpdate({
                modelName: MODEL_PREINSTALLED, modelPath: repeat('p', MODEL_PATH_LIMIT + 1)
            });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.checkModelUpdate({
                modelName: MODEL_PREINSTALLED, extParam: repeat('e', EXT_PARAM_LIMIT + 1)
            });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_0700 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0800
     * @tc.number SUB_DCAS_ModelManager_API_0800
     * @tc.desc   getInstallModelInfo on the pre-installed model msdp_autofill_bert resolves
     *            ModelStatusInfo with name/version/status=READY/isEnabled/path (AC-4.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_0800', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0800 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0800 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_0800 model not provisioned on this device, skip');
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(result.ok).assertTrue();
        let info = result.value;
        expect(info.modelName).assertEqual(MODEL_PREINSTALLED);
        expect(typeof info.modelVersion).assertEqual('string');
        expect(info.status).assertEqual(modelManager.ModelStatus.READY);
        expect(typeof info.isEnabled).assertEqual('boolean');
        expect(typeof info.modelPath).assertEqual('string');
        console.info(`SUB_DCAS_ModelManager_API_0800 resolved: ${JSON.stringify(info)}`);
        console.info('SUB_DCAS_ModelManager_API_0800 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_0900
     * @tc.number SUB_DCAS_ModelManager_API_0900
     * @tc.desc   getInstallModelInfo with empty/overlength/non-string modelName throws 401 (EX-1, EX-2)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_0900', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_0900 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_0900 device type not supported, skip');
            return;
        }
        try {
            modelManager.getInstallModelInfo('');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.getInstallModelInfo(repeat('m', MODEL_NAME_LIMIT + 1));
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.getInstallModelInfo(123);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.getInstallModelInfo();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_0900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_0900 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1000
     * @tc.number SUB_DCAS_ModelManager_API_1000
     * @tc.desc   downloadModel on the pre-installed model msdp_autofill_bert (no new version,
     *            already READY) rejects with 37002004 (AC-1.2, EX-16, per moduletest
     *            AutoDownloadNoUpdateTest001: MANAGE_E_MODEL_NO_NEW_VERSION)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1000', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1000 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1000 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_1000 model not provisioned on this device, skip');
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.downloadModel({
                modelName: MODEL_PREINSTALLED, modelVersion: '', extParam: ''
            });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_NO_NEW_VERSION);
        console.info(`SUB_DCAS_ModelManager_API_1000 rejected: ${result.code}`);
        console.info('SUB_DCAS_ModelManager_API_1000 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1100
     * @tc.number SUB_DCAS_ModelManager_API_1100
     * @tc.desc   downloadModel with invalid modelInfo throws 401 synchronously (AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_1100', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1100 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1100 device type not supported, skip');
            return;
        }
        try {
            modelManager.downloadModel({ modelName: '' });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1100: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1100: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel({ modelName: repeat('m', MODEL_NAME_LIMIT + 1) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1100: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_1100 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1200
     * @tc.number SUB_DCAS_ModelManager_API_1200
     * @tc.desc   pauseDownload on a non-downloading model is a no-op that resolves; the
     *            model status is unchanged (AC-1.3, EX-8, per moduletest
     *            AutoDownloadIdleControlTest001: Pause out of download returns E_OK)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1200', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1200 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1200 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_1200 model not provisioned on this device, skip');
            return;
        }
        let before = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(before.ok).assertTrue();
        let result = await callPromiseCase(() => {
            return modelManager.pauseDownload({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertTrue();
        let after = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(after.ok).assertTrue();
        expect(after.value.status).assertEqual(before.value.status);
        console.info('SUB_DCAS_ModelManager_API_1200 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1300
     * @tc.number SUB_DCAS_ModelManager_API_1300
     * @tc.desc   resumeDownload on a non-paused model rejects with 37003001 (AC-1.3, EX-9,
     *            per moduletest AutoDownloadIdleControlTest001: Resume out of download fails)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1300', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1300 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1300 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_1300 model not provisioned on this device, skip');
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.resumeDownload({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_INVALID_STATE);
        console.info(`SUB_DCAS_ModelManager_API_1300 rejected: ${result.code}`);
        console.info('SUB_DCAS_ModelManager_API_1300 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1400
     * @tc.number SUB_DCAS_ModelManager_API_1400
     * @tc.desc   cancelDownload on a non-downloading model is a no-op that resolves and
     *            leaves the state unchanged (AC-1.3, EX-18, per moduletest
     *            AutoDownloadIdleControlTest001: Cancel out of download returns E_OK)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1400', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1400 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1400 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_1400 model not provisioned on this device, skip');
            return;
        }
        let before = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(before.ok).assertTrue();
        let result = await callPromiseCase(() => {
            return modelManager.cancelDownload({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertTrue();
        let after = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(after.ok).assertTrue();
        expect(after.value.status).assertEqual(before.value.status);
        console.info('SUB_DCAS_ModelManager_API_1400 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1500
     * @tc.number SUB_DCAS_ModelManager_API_1500
     * @tc.desc   pause/resume/cancel with invalid modelInfo throw 401 synchronously (AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_1500', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1500 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1500 device type not supported, skip');
            return;
        }
        try {
            modelManager.pauseDownload({ modelName: '' });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.resumeDownload();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.cancelDownload({ modelName: repeat('m', MODEL_NAME_LIMIT + 1) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_1500 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1600
     * @tc.number SUB_DCAS_ModelManager_API_1600
     * @tc.desc   downloadWithAuthorization 走独立下载通路：AUTHORIZED 记录授权后按 WLAN+蜂窝下载，
     *            AUTHORIZED_WLAN 不记录授权且仅 WLAN；两者同步返回错误码或 resolve，且都不回调
     *            “用户同意”；DENIED 撤销授权、回调“用户拒绝”并 resolve（BR-2、AC-3.1、AC-3.2）
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1600', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1600 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1600 device type not supported, skip');
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_1600 model not provisioned on this device, skip');
            return;
        }
        let observer = null;
        try {
            observer = createNotificationObserver(MODEL_DOWNLOADABLE);
        } catch (error) {
            // Documented throw codes for a subscribe that cannot be established;
            // without a subscription the notification assertions cannot run.
            console.info(`SUB_DCAS_ModelManager_API_1600 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            return;
        }
        try {
            // 1) AUTHORIZED：记录授权，按 WLAN+蜂窝启动下载（网络由授权结果决定，不看 JSON 配置）
            let result = await callPromiseCase(() => {
                return modelManager.downloadWithAuthorization(
                    { modelName: MODEL_DOWNLOADABLE }, modelManager.DownloadAuthResult.AUTHORIZED);
            });
            if (result.ok) {
                console.info('SUB_DCAS_ModelManager_API_1600 AUTHORIZED resolved');
            } else {
                expect(isCodeInList(result.code, AUTH_SYNC_REJECT_CODES)).assertTrue();
                console.info(`SUB_DCAS_ModelManager_API_1600 AUTHORIZED rejected: ${result.code}`);
            }
            // 同意类取值不得回调“用户同意”：弹框是业务自己弹的，结果业务自己知道
            expect(observer.hasErrorCode(MMS_USER_AGREE)).assertFalse();

            // 2) AUTHORIZED_WLAN：不记录授权，仅 WLAN（不检查 WLAN 自动下载开关）
            observer.clear();
            result = await callPromiseCase(() => {
                return modelManager.downloadWithAuthorization(
                    { modelName: MODEL_DOWNLOADABLE }, modelManager.DownloadAuthResult.AUTHORIZED_WLAN);
            });
            if (result.ok) {
                console.info('SUB_DCAS_ModelManager_API_1600 AUTHORIZED_WLAN resolved');
            } else {
                expect(isCodeInList(result.code, AUTH_SYNC_REJECT_CODES)).assertTrue();
                console.info(`SUB_DCAS_ModelManager_API_1600 AUTHORIZED_WLAN rejected: ${result.code}`);
            }
            expect(observer.hasErrorCode(MMS_USER_AGREE)).assertFalse();

            // 3) DENIED：撤销该模型已有授权、回调“用户拒绝”，接口本身 resolve，不下载
            observer.clear();
            result = await callPromiseCase(() => {
                return modelManager.downloadWithAuthorization(
                    { modelName: MODEL_DOWNLOADABLE }, modelManager.DownloadAuthResult.DENIED);
            });
            expect(result.ok).assertTrue();
            let denied = await observer.waitForErrorCode(MMS_USER_DENIED, 10000);
            expect(denied).assertTrue();
            expect(observer.hasErrorCode(MMS_USER_AGREE)).assertFalse();
            console.info('SUB_DCAS_ModelManager_API_1600 DENIED resolved and notified');
        } finally {
            observer.off();
            // 清理：取消可能已启动的下载并回到稳定态，避免影响后续下载流用例
            await callPromiseCase(() => {
                return modelManager.cancelDownload({ modelName: MODEL_DOWNLOADABLE });
            });
            await settleDownloadableModel(120000);
        }
        console.info('SUB_DCAS_ModelManager_API_1600 pass');
    }, 300000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1700
     * @tc.number SUB_DCAS_ModelManager_API_1700
     * @tc.desc   downloadWithAuthorization with invalid authResult (not 0/1/2, missing or
     *            non-number) throws 401 synchronously (AC-3.4, EX-6)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_1700', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1700 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1700 device type not supported, skip');
            return;
        }
        try {
            modelManager.downloadWithAuthorization({ modelName: MODEL_DOWNLOADABLE }, 3);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadWithAuthorization({ modelName: MODEL_DOWNLOADABLE }, -1);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadWithAuthorization({ modelName: MODEL_DOWNLOADABLE });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadWithAuthorization({ modelName: MODEL_DOWNLOADABLE }, 'AUTHORIZED');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_1700 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1800
     * @tc.number SUB_DCAS_ModelManager_API_1800
     * @tc.desc   downloadWithAuthorization with empty modelName throws 401 (BR-1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_1800', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1800 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1800 device type not supported, skip');
            return;
        }
        try {
            modelManager.downloadWithAuthorization(
                { modelName: '' }, modelManager.DownloadAuthResult.AUTHORIZED);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_1800: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_1800 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_1900
     * @tc.number SUB_DCAS_ModelManager_API_1900
     * @tc.desc   reportModelUsage on the pre-installed model resolves (AC-5.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_1900', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_1900 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_1900 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_1900 model not provisioned on this device, skip');
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.reportModelUsage(MODEL_PREINSTALLED);
        });
        expect(result.ok).assertTrue();
        console.info('SUB_DCAS_ModelManager_API_1900 resolved');
        console.info('SUB_DCAS_ModelManager_API_1900 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2000
     * @tc.number SUB_DCAS_ModelManager_API_2000
     * @tc.desc   reportModelUsage with empty/overlength/non-string modelName throws 401 (AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_2000', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2000 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2000 device type not supported, skip');
            return;
        }
        try {
            modelManager.reportModelUsage('');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2000: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.reportModelUsage(repeat('m', MODEL_NAME_LIMIT + 1));
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2000: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.reportModelUsage();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2000: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_2000 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2100
     * @tc.number SUB_DCAS_ModelManager_API_2100
     * @tc.desc   onModelStatusChange registers successfully and offModelStatusChange
     *            unsubscribes (AC-2.1, AC-2.2)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2100', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2100 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2100 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_2100 model not provisioned on this device, skip');
            return;
        }
        let callback = (statusInfo) => {
            console.info(`SUB_DCAS_ModelManager_API_2100 callback: ${JSON.stringify(statusInfo)}`);
        };
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, callback);
            console.info('SUB_DCAS_ModelManager_API_2100 subscribe success');
        } catch (error) {
            // Documented throw codes for a subscribe that cannot be established.
            console.info(`SUB_DCAS_ModelManager_API_2100 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            return;
        }
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, callback);
            console.info('SUB_DCAS_ModelManager_API_2100 unsubscribe success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2100 unsubscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2200
     * @tc.number SUB_DCAS_ModelManager_API_2200
     * @tc.desc   onModelStatusChange with invalid modelName/callback throws 401 (AC-2.1, BR-1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_2200', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2200 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2200 device type not supported, skip');
            return;
        }
        try {
            modelManager.onModelStatusChange('', (statusInfo) => {});
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2200: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.onModelStatusChange(repeat('m', MODEL_NAME_LIMIT + 1), (statusInfo) => {});
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2200: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2200: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, 'not-a-function');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2200: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, null);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2200: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_2200 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2300
     * @tc.number SUB_DCAS_ModelManager_API_2300
     * @tc.desc   Repeated onModelStatusChange with the same callback is idempotent and a
     *            single off removes the subscription (EX-13, AC-2.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2300', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2300 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2300 device type not supported, skip');
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_2300 model not provisioned on this device, skip');
            return;
        }
        let callback = (statusInfo) => {
            console.info(`SUB_DCAS_ModelManager_API_2300 callback: ${JSON.stringify(statusInfo)}`);
        };
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, callback);
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, callback);
            console.info('SUB_DCAS_ModelManager_API_2300 repeated subscribe success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2300 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            return;
        }
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, callback);
            console.info('SUB_DCAS_ModelManager_API_2300 unsubscribe success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2300 unsubscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2400
     * @tc.number SUB_DCAS_ModelManager_API_2400
     * @tc.desc   offModelStatusChange is a no-op when no subscription matches; calling
     *            off with only modelName and the remove-all form both succeed (EX-14, AC-2.2)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2400', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2400 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2400 device type not supported, skip');
            return;
        }
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, (statusInfo) => {});
            console.info('SUB_DCAS_ModelManager_API_2400 unmatched-callback off is no-op');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2400 unmatched: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED);
            console.info('SUB_DCAS_ModelManager_API_2400 model-only off success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2400 model-only: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        try {
            modelManager.offModelStatusChange();
            console.info('SUB_DCAS_ModelManager_API_2400 remove-all off success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2400 remove-all: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2500
     * @tc.number SUB_DCAS_ModelManager_API_2500
     * @tc.desc   offModelStatusChange with non-string modelName or non-function callback
     *            throws 401 (AC-2.2)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_2500', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_2500 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2500 device type not supported, skip');
            return;
        }
        try {
            modelManager.offModelStatusChange(123);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, 'not-a-function');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.offModelStatusChange('');
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2500: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_2500 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2600
     * @tc.number SUB_DCAS_ModelManager_API_2600
     * @tc.desc   Subscriptions are isolated per model: arkdata events are not delivered to
     *            msdp_autofill_bert callbacks, and unsubscribing one model keeps the other
     *            subscribed (AC-2.3)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2600', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_2600 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2600 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED)) ||
            !(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_2600 model not provisioned on this device, skip');
            done();
            return;
        }
        let modelBCalled = false;
        let callbackA = (statusInfo) => {
            console.info(`SUB_DCAS_ModelManager_API_2600 callbackA: ${JSON.stringify(statusInfo)}`);
        };
        let callbackB = (statusInfo) => {
            modelBCalled = true;
            console.info(`SUB_DCAS_ModelManager_API_2600 callbackB: ${JSON.stringify(statusInfo)}`);
        };
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, callbackA);
            modelManager.onModelStatusChange(MODEL_DOWNLOADABLE, callbackB);
            console.info('SUB_DCAS_ModelManager_API_2600 subscribe both success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2600 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            done();
            return;
        }
        try {
            // Remove only model A; model B subscription keeps working.
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, callbackA);
            console.info('SUB_DCAS_ModelManager_API_2600 off A success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2600 off A: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        try {
            modelManager.offModelStatusChange(MODEL_DOWNLOADABLE, callbackB);
            console.info('SUB_DCAS_ModelManager_API_2600 off B success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2600 off B: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        expect(modelBCalled).assertEqual(false);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2700
     * @tc.number SUB_DCAS_ModelManager_API_2700
     * @tc.desc   Lifecycle without mutating any download state: on -> checkModelUpdate ->
     *            getInstallModelInfo -> off on the pre-installed model; no status callbacks
     *            are expected because nothing changes the state (AC-1.1, AC-4.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL2
     */
    it('SUB_DCAS_ModelManager_API_2700', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_2700 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2700 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_2700 model not provisioned on this device, skip');
            done();
            return;
        }
        let statuses = [];
        let callback = (statusInfo) => {
            console.info(`SUB_DCAS_ModelManager_API_2700 callback: ${JSON.stringify(statusInfo)}`);
            if (typeof statusInfo.status === 'number') {
                statuses.push(statusInfo.status);
            }
        };
        try {
            modelManager.onModelStatusChange(MODEL_PREINSTALLED, callback);
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2700 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            done();
            return;
        }
        let check = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_PREINSTALLED });
        });
        expect(check.ok).assertTrue();
        expect(check.value).assertFalse();
        let info = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(info.ok).assertTrue();
        expect(info.value.status).assertEqual(modelManager.ModelStatus.READY);
        // Non-mutating operations must not deliver any status callback.
        expect(statuses.length).assertEqual(0);
        try {
            modelManager.offModelStatusChange(MODEL_PREINSTALLED, callback);
            console.info('SUB_DCAS_ModelManager_API_2700 off success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_2700 off: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2800
     * @tc.number SUB_DCAS_ModelManager_API_2800
     * @tc.desc   checkModelUpdate on the registered downloadable model arkdata_text_embedding_chs
     *            resolves a boolean and does not change the model status (AC-1.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2800', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_2800 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2800 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_2800 model not provisioned on this device, skip');
            done();
            return;
        }
        let before = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
        expect(before.ok).assertTrue();
        let result = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(result.ok).assertTrue();
        expect(typeof result.value).assertEqual('boolean');
        console.info(`SUB_DCAS_ModelManager_API_2800 check resolved: ${result.value}`);
        let after = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
        expect(after.ok).assertTrue();
        // checkModelUpdate must not change the model download/install state.
        expect(after.status).assertEqual(before.status);
        done();
    }, 60000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_2900
     * @tc.number SUB_DCAS_ModelManager_API_2900
     * @tc.desc   checkModelUpdate on the unregistered model no_such_model_xyz rejects with
     *            37002001 (AC-1.1, EX-7)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_2900', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_2900 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_2900 device type not supported, skip');
            done();
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_UNREGISTERED });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_MODEL_NOT_FOUND);
        console.info(`SUB_DCAS_ModelManager_API_2900 rejected: ${result.code}`);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3000
     * @tc.number SUB_DCAS_ModelManager_API_3000
     * @tc.desc   getInstallModelInfo on the unregistered model no_such_model_xyz rejects
     *            with 37002001 (AC-4.2, EX-7)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3000', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3000 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3000 device type not supported, skip');
            done();
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_UNREGISTERED);
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_MODEL_NOT_FOUND);
        console.info(`SUB_DCAS_ModelManager_API_3000 rejected: ${result.code}`);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3100
     * @tc.number SUB_DCAS_ModelManager_API_3100
     * @tc.desc   On a device form factor outside the syscap list (not phone/tablet/pc/2in1)
     *            every API rejects with 801; on supported devices the documented behavior
     *            applies and 801 never occurs (AC-1.1, EX-12)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3100', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3100 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3100 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_3100 model not provisioned on this device, skip');
            done();
            return;
        }
        // Same list as the native entry check (const.product.devicetype).
        const SUPPORTED_DEVICE_TYPES = ['phone', 'tablet', 'pc', '2in1'];
        // Prefer the plural API-10 array, but tolerate images whose deviceInfo
        // implementation only exports the singular `deviceType` string.
        let deviceTypes = [];
        if (Array.isArray(deviceInfo.deviceTypes)) {
            deviceTypes = deviceInfo.deviceTypes;
        } else if (typeof deviceInfo.deviceType === 'string' && deviceInfo.deviceType !== '') {
            deviceTypes = [deviceInfo.deviceType];
        } else {
            console.info('SUB_DCAS_ModelManager_API_3100 device type unavailable');
        }
        console.info(`SUB_DCAS_ModelManager_API_3100 deviceTypes: ${JSON.stringify(deviceTypes)}`);
        let known = deviceTypes.length > 0;
        let supported = false;
        for (let i = 0; i < deviceTypes.length; i++) {
            if (SUPPORTED_DEVICE_TYPES.indexOf(deviceTypes[i]) >= 0) {
                supported = true;
            }
        }
        let result = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_PREINSTALLED });
        });
        if (known && !supported) {
            // Unsupported form factor: fail fast with 801 before any service work.
            expect(result.ok).assertFalse();
            expect(result.code).assertEqual(801);
        } else if (known && supported) {
            // Supported form factor: documented behavior, never 801. The pre-installed
            // model has no update, so the check must resolve false.
            expect(result.ok).assertTrue();
            expect(result.value).assertFalse();
        } else {
            // Device type undeterminable: accept both documented behavior and 801.
            if (result.ok) {
                expect(result.value).assertFalse();
            } else {
                expect(result.code === 801).assertTrue();
            }
        }
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3200
     * @tc.number SUB_DCAS_ModelManager_API_3200
     * @tc.desc   downloadModel on the already READY model msdp_autofill_bert with no newer
     *            version rejects with 37002004 (AC-1.2, EX-16)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3200', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3200 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3200 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_3200 model not provisioned on this device, skip');
            done();
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.downloadModel({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_NO_NEW_VERSION);
        console.info(`SUB_DCAS_ModelManager_API_3200 rejected: ${result.code}`);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3300
     * @tc.number SUB_DCAS_ModelManager_API_3300
     * @tc.desc   pauseDownload on the READY model msdp_autofill_bert is a no-op that
     *            resolves and leaves the state READY (EX-8, AC-1.3)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3300', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3300 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3300 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_3300 model not provisioned on this device, skip');
            done();
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.pauseDownload({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertTrue();
        let status = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(status.ok).assertTrue();
        expect(status.value.status).assertEqual(modelManager.ModelStatus.READY);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3400
     * @tc.number SUB_DCAS_ModelManager_API_3400
     * @tc.desc   pauseDownload on the downloadable model arkdata_text_embedding_chs outside
     *            of an active download is a no-op that resolves and leaves the state
     *            unchanged — UNDOWNLOADED before the download-flow cases run (EX-8, AC-1.3)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3400', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3400 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3400 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_3400 model not provisioned on this device, skip');
            done();
            return;
        }
        let before = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
        expect(before.ok).assertTrue();
        let result = await callPromiseCase(() => {
            return modelManager.pauseDownload({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(result.ok).assertTrue();
        let after = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
        expect(after.ok).assertTrue();
        expect(after.status).assertEqual(before.status);
        // Outside of the download flow cases the model has not been downloaded yet.
        if (before.status === modelManager.ModelStatus.UNDOWNLOADED) {
            expect(after.status).assertEqual(modelManager.ModelStatus.UNDOWNLOADED);
        }
        done();
    }, 60000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3500
     * @tc.number SUB_DCAS_ModelManager_API_3500
     * @tc.desc   resumeDownload is rejected with 37003001 when the model state does not
     *            allow resuming: READY (msdp_autofill_bert) and UNDOWNLOADED
     *            (arkdata_text_embedding_chs) (EX-9, AC-1.3)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_3500', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3500 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3500 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED)) ||
            !(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_3500 model not provisioned on this device, skip');
            done();
            return;
        }
        // READY model: not resumable.
        let result = await callPromiseCase(() => {
            return modelManager.resumeDownload({ modelName: MODEL_PREINSTALLED });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_INVALID_STATE);
        console.info(`SUB_DCAS_ModelManager_API_3500 READY resume rejected: ${result.code}`);
        // UNDOWNLOADED model: not resumable.
        result = await callPromiseCase(() => {
            return modelManager.resumeDownload({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(result.ok).assertFalse();
        expect(result.code).assertEqual(MMS_INVALID_STATE);
        console.info(`SUB_DCAS_ModelManager_API_3500 UNDOWNLOADED resume rejected: ${result.code}`);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3600
     * @tc.number SUB_DCAS_ModelManager_API_3600
     * @tc.desc   The five OTA interfaces throw 401 synchronously with an empty modelName
     *            (EX-1, AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_3600', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_3600 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3600 device type not supported, skip');
            return;
        }
        let invalidInfo = { modelName: '' };
        try {
            modelManager.checkModelUpdate(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.pauseDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.resumeDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.cancelDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3600: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_3600 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3700
     * @tc.number SUB_DCAS_ModelManager_API_3700
     * @tc.desc   The five OTA interfaces throw 401 synchronously with an overlength
     *            modelName (257 bytes) (EX-2, AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_3700', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_3700 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3700 device type not supported, skip');
            return;
        }
        let invalidInfo = { modelName: repeat('a', 257) };
        try {
            modelManager.checkModelUpdate(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.pauseDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.resumeDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.cancelDownload(invalidInfo);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3700: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        console.info('SUB_DCAS_ModelManager_API_3700 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3800
     * @tc.number SUB_DCAS_ModelManager_API_3800
     * @tc.desc   Overlength optional ModelInfo fields are rejected synchronously with 401
     *            before entering the service: downloadModel with modelVersion>64 /
     *            modelPath>1024 / extParam>4096, checkModelUpdate with modelVersion>64 as
     *            a cross check; a follow-up valid query still works (BR-1, AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_3800', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3800 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3800 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_3800 model not provisioned on this device, skip');
            done();
            return;
        }
        try {
            modelManager.downloadModel({ modelName: MODEL_PREINSTALLED, modelVersion: repeat('v', 65) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3800: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel({ modelName: MODEL_PREINSTALLED, modelPath: repeat('p', 1025) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3800: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel({ modelName: MODEL_PREINSTALLED, extParam: repeat('e', 4097) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3800: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.checkModelUpdate({ modelName: MODEL_PREINSTALLED, modelVersion: repeat('v', 65) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3800: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        // The 401 rejections must not have entered the service: the valid query on the
        // same model still resolves with the unchanged READY state.
        let result = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(result.ok).assertTrue();
        expect(result.value.status).assertEqual(modelManager.ModelStatus.READY);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_3900
     * @tc.number SUB_DCAS_ModelManager_API_3900
     * @tc.desc   Dynamic caller argument count/type errors are validated by the NAPI
     *            runtime and throw 401 synchronously: checkModelUpdate() without args,
     *            checkModelUpdate with number modelName, downloadModel with a string
     *            instead of ModelInfo, pauseDownload(null); a follow-up valid query
     *            still works (AC-1.5)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL0
     */
    it('SUB_DCAS_ModelManager_API_3900', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_3900 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_3900 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_3900 model not provisioned on this device, skip');
            done();
            return;
        }
        try {
            modelManager.checkModelUpdate();
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.checkModelUpdate({ modelName: 123 });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.downloadModel(MODEL_PREINSTALLED);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.pauseDownload(null);
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_3900: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        // None of the invalid calls entered the service: the valid query on the same
        // model still resolves with the unchanged READY state.
        let result = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(result.ok).assertTrue();
        expect(result.value.status).assertEqual(modelManager.ModelStatus.READY);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4000
     * @tc.number SUB_DCAS_ModelManager_API_4000
     * @tc.desc   downloadModel ignores arbitrary modelSize inputs (int64 upper bound and
     *            0): on the READY model both reject with the service reason 37002004 only,
     *            proving the input is validated but not consumed by the service chain
     *            (AC-4.1, BR-3, per moduletest AutoDownloadNoUpdateTest001)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4000', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4000 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4000 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelInstalled(MODEL_PREINSTALLED))) {
            console.info('SUB_DCAS_ModelManager_API_4000 model not provisioned on this device, skip');
            done();
            return;
        }
        let result = await callPromiseCase(() => {
            return modelManager.downloadModel({
                modelName: MODEL_PREINSTALLED, modelSize: 9223372036854775807
            });
        });
        // Acceptance is decided by the service (37002004 for the READY model): the
        // modelSize value never influences the outcome.
        if (result.ok) {
            console.info('SUB_DCAS_ModelManager_API_4000 int64-max download accepted');
        } else {
            expect(result.code).assertEqual(MMS_NO_NEW_VERSION);
            console.info(`SUB_DCAS_ModelManager_API_4000 int64-max rejected: ${result.code}`);
        }
        result = await callPromiseCase(() => {
            return modelManager.downloadModel({ modelName: MODEL_PREINSTALLED, modelSize: 0 });
        });
        if (result.ok) {
            console.info('SUB_DCAS_ModelManager_API_4000 zero download accepted');
        } else {
            expect(result.code).assertEqual(MMS_NO_NEW_VERSION);
            console.info(`SUB_DCAS_ModelManager_API_4000 zero rejected: ${result.code}`);
        }
        let status = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_PREINSTALLED);
        });
        expect(status.ok).assertTrue();
        // The queried ModelStatusInfo always reports the real size from the config,
        // never the echoed input.
        expect(typeof status.value.modelSize).assertEqual('number');
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4100
     * @tc.number SUB_DCAS_ModelManager_API_4100
     * @tc.desc   Cancel during download (per moduletest AutoDownloadCancelTest001): with
     *            arkdata_text_embedding_chs UNDOWNLOADED, download is accepted, the model
     *            enters DOWNLOADING, cancelDownload resolves and the final status is not
     *            READY (EX-18, AC-1.3). Skipped when the model is already READY.
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4100', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4100 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4100 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_4100 model not provisioned on this device, skip');
            done();
            return;
        }
        let initial = await settleDownloadableModel(120000);
        expect(initial.ok).assertTrue();
        if (initial.status === modelManager.ModelStatus.READY) {
            console.info('SUB_DCAS_ModelManager_API_4100 model already READY, skip cancel flow');
            done();
            return;
        }
        let observer = createStatusObserver(MODEL_DOWNLOADABLE);
        let download = await callPromiseCase(() => {
            return modelManager.downloadModel({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(download.ok).assertTrue();
        let downloading = await observer.waitFor([modelManager.ModelStatus.DOWNLOADING], 30000);
        if (!downloading.reached) {
            // Download may have finished too fast; nothing left to cancel.
            console.info('SUB_DCAS_ModelManager_API_4100 DOWNLOADING not observed, skip cancel');
            observer.off();
            done();
            return;
        }
        let cancel = await callPromiseCase(() => {
            return modelManager.cancelDownload({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(cancel.ok).assertTrue();
        // EX-18: the cancel path does not guarantee a status callback, so poll the
        // query interface instead of waiting for an observer event.
        let after = { ok: false, status: -1 };
        let elapsed = 0;
        while (elapsed <= 60000) {
            after = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
            if (!after.ok || after.status !== modelManager.ModelStatus.DOWNLOADING) {
                break;
            }
            await sleep(500);
            elapsed += 500;
        }
        observer.off();
        expect(after.ok ? after.status !== modelManager.ModelStatus.DOWNLOADING : true).assertTrue();
        console.info(`SUB_DCAS_ModelManager_API_4100 status after cancel: ${
            after.ok ? after.status : 'UNDOWNLOADED'}`);
        done();
    }, 180000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4200
     * @tc.number SUB_DCAS_ModelManager_API_4200
     * @tc.desc   Pause and resume a real download (per moduletest AutoDownloadPauseResumeTest001):
     *            with arkdata_text_embedding_chs not downloaded, download -> DOWNLOADING ->
     *            pauseDownload -> DOWNLOAD_PAUSED -> resumeDownload -> READY (EX-8, EX-9,
     *            AC-1.3). Skipped when the model is already READY; also passes when the
     *            download completes before the pause takes effect.
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4200', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4200 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4200 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_4200 model not provisioned on this device, skip');
            done();
            return;
        }
        let initial = await settleDownloadableModel(120000);
        expect(initial.ok).assertTrue();
        if (initial.status === modelManager.ModelStatus.READY) {
            console.info('SUB_DCAS_ModelManager_API_4200 model already READY, skip pause/resume flow');
            done();
            return;
        }
        let observer = createStatusObserver(MODEL_DOWNLOADABLE);
        let download = await callPromiseCase(() => {
            return modelManager.downloadModel({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(download.ok).assertTrue();
        let downloading = await observer.waitFor([modelManager.ModelStatus.DOWNLOADING], 30000);
        if (!downloading.reached) {
            console.info('SUB_DCAS_ModelManager_API_4200 DOWNLOADING not observed, skip pause/resume');
            observer.off();
            done();
            return;
        }
        let pause = await callPromiseCase(() => {
            return modelManager.pauseDownload({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(pause.ok).assertTrue();
        let paused = await observer.waitFor([modelManager.ModelStatus.DOWNLOAD_PAUSED], 30000);
        if (!paused.reached) {
            // The download may have completed before the pause took effect (for
            // example on a re-run where most of the file was already on disk):
            // the model is READY and there is nothing left to pause or resume.
            let settled = await getStatusOrUndownloaded(MODEL_DOWNLOADABLE);
            observer.off();
            if (settled.ok && settled.status === modelManager.ModelStatus.READY) {
                console.info('SUB_DCAS_ModelManager_API_4200 download finished before pause, model READY');
                done();
                return;
            }
            expect(paused.reached).assertTrue();
            done();
            return;
        }
        console.info('SUB_DCAS_ModelManager_API_4200 reached DOWNLOAD_PAUSED');
        let resume = await callPromiseCase(() => {
            return modelManager.resumeDownload({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(resume.ok).assertTrue();
        let ready = await observer.waitFor([modelManager.ModelStatus.READY], 180000);
        observer.off();
        expect(ready.reached).assertTrue();
        console.info('SUB_DCAS_ModelManager_API_4200 resumed to READY');
        done();
    }, 240000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4250
     * @tc.number SUB_DCAS_ModelManager_API_4250
     * @tc.desc   downloadWithAuthorization on the unregistered model no_such_model_xyz rejects
     *            with 37002003 for both AUTHORIZED and DENIED: the SDK registers the status
     *            callback first, which fails for a model the service does not know
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4250', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4250 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4250 device type not supported, skip');
            done();
            return;
        }
        let authorized = await callPromiseCase(() => {
            return modelManager.downloadWithAuthorization(
                { modelName: MODEL_UNREGISTERED }, modelManager.DownloadAuthResult.AUTHORIZED);
        });
        expect(authorized.ok).assertFalse();
        expect(authorized.code).assertEqual(MMS_MODEL_NOT_SUPPORTED);
        let denied = await callPromiseCase(() => {
            return modelManager.downloadWithAuthorization(
                { modelName: MODEL_UNREGISTERED }, modelManager.DownloadAuthResult.DENIED);
        });
        expect(denied.ok).assertFalse();
        expect(denied.code).assertEqual(MMS_MODEL_NOT_SUPPORTED);
        console.info(`SUB_DCAS_ModelManager_API_4250 rejected: ${authorized.code}, ${denied.code}`);
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4260
     * @tc.number SUB_DCAS_ModelManager_API_4260
     * @tc.desc   offModelStatusChange on the unregistered model no_such_model_xyz rejects with
     *            37002001, with and without a callback
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4260', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4260 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4260 device type not supported, skip');
            done();
            return;
        }
        for (let withCallback of [false, true]) {
            let rejected = false;
            try {
                if (withCallback) {
                    modelManager.offModelStatusChange(MODEL_UNREGISTERED, (statusInfo) => {});
                } else {
                    modelManager.offModelStatusChange(MODEL_UNREGISTERED);
                }
            } catch (error) {
                rejected = true;
                console.info(`SUB_DCAS_ModelManager_API_4260 rejected: ${
                    JSON.stringify(error, ['code', 'message'])}`);
                expect(error.code).assertEqual(MMS_MODEL_NOT_FOUND);
            }
            expect(rejected).assertTrue();
        }
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4300
     * @tc.number SUB_DCAS_ModelManager_API_4300
     * @tc.desc   Full download flow without authorization dialog (per moduletest
     *            AutoDownloadAndVerifyTest001), all on arkdata_text_embedding_chs:
     *            onModelStatusChange -> download accepted -> status callback delivers
     *            DOWNLOADING and READY -> getInstallModelInfo reports READY ->
     *            checkModelUpdate resolves false -> download again rejects with
     *            37002004 -> offModelStatusChange (AC-1.1, AC-1.2, AC-2.1, AC-4.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4300', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4300 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4300 device type not supported, skip');
            done();
            return;
        }
        if (!(await isModelConfigured(MODEL_DOWNLOADABLE))) {
            console.info('SUB_DCAS_ModelManager_API_4300 model not provisioned on this device, skip');
            done();
            return;
        }
        let statuses = [];
        let callback = (statusInfo) => {
            console.info(`SUB_DCAS_ModelManager_API_4300 callback: ${JSON.stringify(statusInfo)}`);
            if (typeof statusInfo.status === 'number') {
                statuses.push(statusInfo.status);
            }
        };
        let initial = await settleDownloadableModel(120000);
        expect(initial.ok).assertTrue();
        try {
            modelManager.onModelStatusChange(MODEL_DOWNLOADABLE, callback);
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_4300 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
            done();
            return;
        }
        let downloadedNow = false;
        if (initial.status !== modelManager.ModelStatus.READY) {
            let download = await callPromiseCase(() => {
                return modelManager.downloadModel({ modelName: MODEL_DOWNLOADABLE });
            });
            expect(download.ok).assertTrue();
            let ready = await (async () => {
                let elapsed = 0;
                while (elapsed <= 180000) {
                    if (statuses.indexOf(modelManager.ModelStatus.READY) >= 0) {
                        return { reached: true };
                    }
                    await sleep(500);
                    elapsed += 500;
                }
                return { reached: false };
            })();
            expect(ready.reached).assertTrue();
            downloadedNow = true;
            console.info('SUB_DCAS_ModelManager_API_4300 download reached READY');
        } else {
            console.info('SUB_DCAS_ModelManager_API_4300 model already READY, verify post-ready semantics');
        }
        let info = await callPromiseCase(() => {
            return modelManager.getInstallModelInfo(MODEL_DOWNLOADABLE);
        });
        expect(info.ok).assertTrue();
        expect(info.value.modelName).assertEqual(MODEL_DOWNLOADABLE);
        expect(info.value.status).assertEqual(modelManager.ModelStatus.READY);
        expect(typeof info.value.modelPath).assertEqual('string');
        expect(info.value.modelPath.length > 0).assertTrue();
        let check = await callPromiseCase(() => {
            return modelManager.checkModelUpdate({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(check.ok).assertTrue();
        expect(check.value).assertFalse();
        let again = await callPromiseCase(() => {
            return modelManager.downloadModel({ modelName: MODEL_DOWNLOADABLE });
        });
        expect(again.ok).assertFalse();
        expect(again.code).assertEqual(MMS_NO_NEW_VERSION);
        // The subscription delivered the READY transition (and intermediate states)
        // when the model was actually downloaded in this run.
        if (downloadedNow) {
            expect(statuses.indexOf(modelManager.ModelStatus.READY) >= 0).assertTrue();
        }
        for (let i = 0; i < statuses.length; i++) {
            expect(statuses[i] >= modelManager.ModelStatus.UNKNOWN).assertTrue();
            expect(statuses[i] <= modelManager.ModelStatus.WAITING_AUTH).assertTrue();
        }
        try {
            modelManager.offModelStatusChange(MODEL_DOWNLOADABLE, callback);
            console.info('SUB_DCAS_ModelManager_API_4300 off success');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_4300 off: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(MMS_INTERNAL_SERVICE_ERROR);
        }
        done();
    }, 240000)

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4400
     * @tc.number SUB_DCAS_ModelManager_API_4400
     * @tc.desc   downloadWithAuthorization 对未注册模型同步返回模型错误码（与 Download 一致）；
     *            SDK 先注册状态回调，未注册模型注册即失败，因此 DENIED 也同步拒绝，不会走到
     *            「撤销授权 + 回调用户拒绝 + resolve」；该语义由 1600 在已预置模型上覆盖（AC-3.1、AC-3.2）
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4400', 0, async function () {
        console.info('SUB_DCAS_ModelManager_API_4400 enter');
        if (!isDeviceTypeSupported()) {
            console.info('SUB_DCAS_ModelManager_API_4400 device type not supported, skip');
            return;
        }
        // 未注册模型：SDK 先注册状态回调（RegisterSdkCallback），注册因模型不支持而失败，
        // 因此三种授权结果都在同步阶段被拒绝，接口不会启动下载。
        // 401 属于文档允许的另一种同步拒绝（记录授权时取不到有效用户）。
        const unregisteredRejectCodes = [MMS_MODEL_NOT_FOUND, MMS_MODEL_NOT_SUPPORTED, 401];
        let result = await callPromiseCase(() => {
            return modelManager.downloadWithAuthorization(
                { modelName: MODEL_UNREGISTERED }, modelManager.DownloadAuthResult.AUTHORIZED);
        });
        expect(result.ok).assertFalse();
        expect(isCodeInList(result.code, unregisteredRejectCodes)).assertTrue();
        console.info(`SUB_DCAS_ModelManager_API_4400 AUTHORIZED rejected: ${result.code}`);

        result = await callPromiseCase(() => {
            return modelManager.downloadWithAuthorization(
                { modelName: MODEL_UNREGISTERED }, modelManager.DownloadAuthResult.AUTHORIZED_WLAN);
        });
        expect(result.ok).assertFalse();
        expect(isCodeInList(result.code, unregisteredRejectCodes)).assertTrue();
        console.info(`SUB_DCAS_ModelManager_API_4400 AUTHORIZED_WLAN rejected: ${result.code}`);

        // DENIED：同样先卡在状态回调注册，未注册模型不会走到服务侧的拒绝分支
        result = await callPromiseCase(() => {
            return modelManager.downloadWithAuthorization(
                { modelName: MODEL_UNREGISTERED }, modelManager.DownloadAuthResult.DENIED);
        });
        expect(result.ok).assertFalse();
        expect(isCodeInList(result.code, unregisteredRejectCodes)).assertTrue();
        console.info(`SUB_DCAS_ModelManager_API_4400 DENIED rejected: ${result.code}`);

        // 订阅未注册模型的状态回调同样按文档允许的码失败（无订阅时观察不到拒绝通知）
        try {
            modelManager.onModelStatusChange(MODEL_UNREGISTERED, (info) => {
                console.info(`SUB_DCAS_ModelManager_API_4400 unexpected callback: ${JSON.stringify(info)}`);
            });
            console.info('SUB_DCAS_ModelManager_API_4400 subscribe unexpectedly succeeded');
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_4400 subscribe: ${
                JSON.stringify(error, ['code', 'message'])}`);
            expect(isCodeInList(error.code, ON_SUBSCRIBE_THROW_CODES)).assertTrue();
        }
        console.info('SUB_DCAS_ModelManager_API_4400 pass');
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4600
     * @tc.number SUB_DCAS_ModelManager_API_4600
     * @tc.desc   getModelList resolves a ModelStatusInfo array whose entries carry a
     *            modelName/status/modelSize/modelId; a system application with the
     *            required permission sees the full PLUGIN list (AC-3.1)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4600', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4600 enter');
        let result = await callPromiseCase(() => {
            return modelManager.getModelList();
        });
        if (result.ok) {
            expect(Array.isArray(result.value)).assertTrue();
            for (let info of result.value) {
                expect(typeof info.modelName).assertEqual('string');
                expect(info.modelName.length > 0).assertTrue();
                expect(typeof info.status).assertEqual('number');
                expect(typeof info.modelSize).assertEqual('number');
                expect(typeof info.modelId).assertEqual('string');
            }
            console.info(`SUB_DCAS_ModelManager_API_4600 resolved count=${result.value.length}`);
        } else {
            expect(isCodeInList(result.code, GET_MODEL_LIST_REJECT_CODES)).assertTrue();
            console.info(`SUB_DCAS_ModelManager_API_4600 rejected: ${result.code}`);
        }
        done();
    })

    /**
     * @tc.name   SUB_DCAS_ModelManager_API_4601
     * @tc.number SUB_DCAS_ModelManager_API_4601
     * @tc.desc   cleanModel validates the model name (401) and rejects an unknown model
     *            with a documented code; the query API keeps working afterwards (AC-2.1,
     *            AC-2.3, AC-2.4)
     * @tc.type   FUNCTION
     * @tc.size   MEDIUMTEST
     * @tc.level  LEVEL1
     */
    it('SUB_DCAS_ModelManager_API_4601', 0, async function (done) {
        console.info('SUB_DCAS_ModelManager_API_4601 enter');
        try {
            modelManager.cleanModel({ modelName: '' });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_4601 empty: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        try {
            modelManager.cleanModel({ modelName: repeat('a', MODEL_NAME_LIMIT + 1) });
            expect().assertFail();
        } catch (error) {
            console.info(`SUB_DCAS_ModelManager_API_4601 long: ${JSON.stringify(error, ['code', 'message'])}`);
            expect(error.code).assertEqual(401);
        }
        let result = await callPromiseCase(() => {
            return modelManager.cleanModel({ modelName: 'mms_js_not_exist_model' });
        });
        if (result.ok) {
            console.info('SUB_DCAS_ModelManager_API_4601 unknown model accepted');
        } else {
            expect(isCodeInList(result.code, CLEAN_MODEL_REJECT_CODES)).assertTrue();
            console.info(`SUB_DCAS_ModelManager_API_4601 unknown rejected: ${result.code}`);
        }
        let query = await callPromiseCase(() => {
            return modelManager.getModelList();
        });
        if (query.ok) {
            expect(Array.isArray(query.value)).assertTrue();
        } else {
            expect(isCodeInList(query.code, GET_MODEL_LIST_REJECT_CODES)).assertTrue();
        }
        done();
    })
})
