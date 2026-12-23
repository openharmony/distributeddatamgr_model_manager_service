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

// Command-line smoke test for the lite model manager client. It links the
// same libmms_client.so SDK that applications use and drives the cloud
// download/update flow over ipc_single:
//
//   mms_client_test check    <modelName>
//   mms_client_test info     <modelName>
//   mms_client_test download <modelName>
//   mms_client_test pause    <modelName>
//   mms_client_test resume   <modelName>
//   mms_client_test cancel   <modelName>
//   mms_client_test monitor  <modelName>   (register callback, then wait)

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>

#include "imodel_status_callback.h"
#include "mms_client.h"
#include "model_download_info.h"

using OHOS::sptr;
using namespace OHOS::ModelManagerService;

namespace {
// Command line: mms_client_test <command> <modelName>.
constexpr int MMS_TEST_MIN_ARGS = 3;
constexpr int MMS_TEST_ARG_COMMAND = 1;
constexpr int MMS_TEST_ARG_MODEL = 2;
constexpr unsigned int MMS_TEST_DOWNLOAD_WAIT_SEC = 2;
constexpr int MMS_TEST_MONITOR_SEC = 60;
constexpr int MMS_TEST_EXIT_FAILED = 2;

class TestStatusCallback : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        printf("[mms-test] status model=%s state=%d progress=%u err=%d\n",
               info.GetName().c_str(), static_cast<int>(info.GetStatus()),
               static_cast<unsigned>(info.GetProgress()), error);
        return 0;
    }
};

void Usage(const char *prog)
{
    printf("Usage: %s <check|info|download|pause|resume|cancel|monitor> <modelName>\n", prog);
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < MMS_TEST_MIN_ARGS) {
        Usage(argv[0]);
        return 1;
    }
    std::string cmd = argv[MMS_TEST_ARG_COMMAND];
    std::string modelName = argv[MMS_TEST_ARG_MODEL];

    ModelDownloadInfo info(modelName);
    MMSClient &client = MMSClient::GetInstance();
    int32_t rc = 0;

    if (cmd == "check") {
        bool available = false;
        rc = client.CheckUpdate(info, available);
        printf("[mms-test] CheckUpdate rc=%d updateAvailable=%d\n", rc, available ? 1 : 0);
    } else if (cmd == "info") {
        rc = client.GetInstallInfo(modelName, info);
        printf("[mms-test] GetInstallInfo rc=%d state=%d version=%s path=%s\n", rc,
               static_cast<int>(info.GetStatus()), info.GetVersion().c_str(),
               info.GetPath().c_str());
    } else if (cmd == "download") {
        sptr<TestStatusCallback> cb(new TestStatusCallback());
        client.RegisterStatusCallback(info, cb);
        rc = client.Download(info);
        printf("[mms-test] Download rc=%d\n", rc);
        sleep(MMS_TEST_DOWNLOAD_WAIT_SEC);
    } else if (cmd == "pause") {
        rc = client.Pause(info);
        printf("[mms-test] Pause rc=%d\n", rc);
    } else if (cmd == "resume") {
        rc = client.Resume(info);
        printf("[mms-test] Resume rc=%d\n", rc);
    } else if (cmd == "cancel") {
        rc = client.Cancel(info);
        printf("[mms-test] Cancel rc=%d\n", rc);
    } else if (cmd == "monitor") {
        sptr<TestStatusCallback> cb(new TestStatusCallback());
        rc = client.RegisterStatusCallback(info, cb);
        printf("[mms-test] RegisterStatusCallback rc=%d, waiting for events...\n", rc);
        for (int i = 0; i < MMS_TEST_MONITOR_SEC; ++i) {
            sleep(1);
        }
    } else {
        Usage(argv[0]);
        return 1;
    }
    return rc == 0 ? 0 : MMS_TEST_EXIT_FAILED;
}
