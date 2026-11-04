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

#ifndef MMS_COMMON_H
#define MMS_COMMON_H

#ifndef MMS_CLOSED_SOURCE_ENABLED
#define MMS_CLOSED_SOURCE_ENABLED 1
#endif

namespace OHOS {
namespace ModelManagerService {

const std::string MMS_SERVICE_BOX_PATH = "/data/service/el1/public/dcas_service/";
// Unified staging directory for downloaded model ZIP packages. The package is
// downloaded here first and then extracted into the model-specific directory.
const std::string MMS_MODEL_PACKAGE_PATH = MMS_SERVICE_BOX_PATH + "models/";
const std::string PERMISSION_MMS_OTA = "ohos.permission.DCAS_OTA_PERMISSION";
const std::string PERMISSION_MMS_RUNTIME = "ohos.permission.DCAS_RUN_MODEL";
const std::string PERMISSION_MMS_AUTH_MODEL = "ohos.permission.AUTH_MODEL_DOWNLOAD";
constexpr int CONFIG_FILE_PERMISSION = 0700;
constexpr int MODEL_FILE_PERMISSION = 0644;
constexpr int MODEL_FILE_DIR_PERMISSION = 0755;
const std::string CLOUD_ROM_PATH = "/data/service/el1/public/update/cloudRom/";
const std::string PRODUCT_VERSION_KEY = "const.comp.hl.product_base_version.real";
const std::string UPDATE_TYPE_CLOUD_ROM = "CLOUD_ROM";
const std::string UPDATE_TYPE_PLUGIN = "PLUGIN";
const std::string UPDATE_TYPE_HTTPS = "HTTPS";

// ---- HTTPS cloud configuration (use_cloud_config = true) ----
// Read-only server descriptor shipped in the ROM.
const std::string MMS_CLOUD_SERVER_CONFIG_PATH = "/system/etc/cloud_config/mms_cloud_server.json";
// Local authoritative model list generated from and refreshed against the
// cloud support_models.json.
const std::string MMS_INSTALL_MODEL_LIST = "install_models.json";
// Cloud layout, relative to serverBaseUrl.
const std::string MMS_CLOUD_SUPPORT_LIST = "support_models.json";
const std::string MMS_CLOUD_MODELS_DIR = "models/";
const std::string MMS_CLOUD_VERSION_DESC = "version.json";
// Installed-version baseline when the model has never been downloaded.
const std::string MMS_MODEL_VERSION_UNINSTALLED = "v0_0";
// Preference keys.
const std::string PREF_KEY_CLOUD_REFRESH_TIME = "mms_cloud_refresh_time";
const std::string PREF_KEY_INSTALL_VERSION_PREFIX = "mms_install_version_";

// Auth dialog ability constants
// MMS_AUTH_ABILITY_BUNDLE is closed-source specific and must NOT appear in the
// open-source repo. Retrieve it via IModelDownloadAdapter::GetAuthAppName()
// from the closed-source adapter.
constexpr const char* MMS_AUTH_DIALOG_ABILITY = "DcasAuthDialogAbility";
const std::string MMS_AUTH_PATH = MMS_SERVICE_BOX_PATH + "auth/";

// Want parameter keys for auth dialog
constexpr const char* PARAM_MODEL_NAME   = "modelName";
constexpr const char* PARAM_WINDOW_LEFT   = "windowLeft";
constexpr const char* PARAM_WINDOW_TOP    = "windowTop";
constexpr const char* PARAM_WINDOW_WIDTH  = "windowWidth";
constexpr const char* PARAM_WINDOW_HEIGHT = "windowHeight";
constexpr const char* PARAM_MODEL_SIZE = "modelSize";
constexpr const char* PARAM_TOKEN_KEY  = "tokenKey";
constexpr const char* PARAM_IS_UPDATE  = "isUpdate";
constexpr const char* PARAM_AUTH_CALLBACK = "authCallback";

constexpr static int32_t ERROR_USERID = -1;

struct AppInfo {
    std::string bundleName;
    int32_t tokenType = -1;
    int32_t userId = ERROR_USERID;
    uint32_t tokenId = 0;
    int32_t appIndex = 0;
};

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_COMMON_H