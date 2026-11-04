# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的 HTTPS 下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_manager_service_architecture.png)

模型管理服务主要由框架层与系统服务层两部分组成：

- **框架层**：以 innerkit（C++）形式对系统服务提供接口；通过 IPC 与模型管理 SA 通信，发起模型的下载、更新、暂停/恢复等请求。
- **系统服务层**：作为独立系统服务运行，负责 SA 生命周期管理、公共事件订阅与权限校验；通过框架层的下载管理、文件管理与配置管理等模块完成具体业务。

该 SA 运行在名为 `dcas_service` 的独立进程中：随系统开机启动，若连续 60s 无业务交互则自动退出，待有请求时再按需拉起。

## 目录

```
/foundation/distributeddatamgr/model_manager_service
├── common                     # 公共头文件、常量与错误码
├── etc                        # 系统能力（SA）配置与 init 启动配置
│   ├── cloud_config           # 云端服务器描述文件（mms_cloud_server.json）
│   ├── init                   # init 启动/服务配置
│   └── sa_profile             # SA profile
├── figures                    # 架构图
├── framework                  # 框架层：下载、文件、配置等管理模块
│   ├── common                 # 公共事件订阅
│   └── native                 # 模型管理
├── interfaces                 # 对外接口
│   └── innerkits              # 对系统服务提供的 C++ 接口
├── client                     # 模型管理客户端实现
├── model_repository_demo      # HTTPS 模型仓库参考样例（示例配置与模型包）
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── test                       # 单元测试与模糊测试
│   ├── unittest               # 单元测试
│   │   ├── client
│   │   └── model_manager
│   └── fuzztest               # 模糊测试
└── utils                      # 工具模块：解压、文件、定时器、加密等
```

## 构建

本组件属于 OpenHarmony 构建系统，作为 `distributeddatamgr` 子系统进行构建。在仓库根目录（即 `repo` 拉取后的代码根目录，如 `repo sync` 之后）执行以下命令。

编译部件（服务 + 客户端库 + 配置）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service
```

编译用例（单元测试 + 模糊测试）：

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

服务通过内置 HTTPS 下载模型，服务器地址来自随镜像下发的云端描述文件，无需额外的下载组件。

## 说明

### 接口说明

模型管理通过 `MMSClient`（单例）向系统服务提供主要能力：

| 接口名 | 描述 |
|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | 检查指定模型是否有可用更新 |
| `Download(const ModelDownloadInfo &info)` | 下载并安装指定模型 |
| `Pause(const ModelDownloadInfo &info)` | 暂停模型下载 |
| `Resume(const ModelDownloadInfo &info)` | 恢复已暂停的模型下载 |
| `Cancel(const ModelDownloadInfo &info)` | 取消模型下载 |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | 获取模型的安装信息（版本、状态、进度等） |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | 注册模型状态回调，接收下载/安装状态变更 |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | 反注册模型状态回调 |

### 权限与接口关联

模型下载相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`、`CheckUpdate`、`Pause`、`Resume`、`Cancel`、`GetInstallInfo`、`RegisterStatusCallback`、`UnregisterStatusCallback` |

### HTTPS 云端配置

服务从 HTTPS 模型服务器获取全部模型元数据与模型包：

- **服务器描述文件**：源文件为 `code/foundation/distributeddatamgr/model_manager_service/etc/cloud_config/mms_cloud_server.json`，随镜像编译并只读安装到设备的 `/system/etc/cloud_config/mms_cloud_server.json`。它是服务获知模型服务器地址的唯一来源：只包含一个 `serverBaseUrl` 字段，其它所有地址（支持清单、版本描述文件与模型包）都基于它拼接。修改该文件即可让设备切换到其它模型服务器。
- **支持清单**：`<serverBaseUrl>support_models.json`，每个条目包含 `modelName`、`enable`、`supportVersions`、`updateType`（`"HTTPS"`）。
- **版本描述文件**：`models/<modelName>/v<major>/version.json`，包含 `versionCode`、`checksum`、`packageSize` 以及可选的 `packageUrl`（缺省时由 `serverBaseUrl` 拼出）。
- **本地权威清单**：`/data/service/el1/public/dcas_service/install_models.json`，依据云端清单生成并刷新；已安装版本与刷新时间保存在 Preference 中，刷新时予以保留。

版本与网络规则：

- 版本格式为 `v<major>_<minor>`。从未下载的模型为 `v0_0`；`CheckUpdate` 为本地比较，不触发网络。
- 允许跨大版本下载，但不自动跨大版本升级；未安装模型解析为最新大版本/小版本。
- `enable=false` 仅禁止未安装模型的新下载，已安装模型可继续使用。
- 所有网络动作强制 Wi-Fi。下载包先暂存在统一的 `models/` 目录，再安装到 `models/<modelName>/<version>/`。

仓内提供了一套可直接托管的参考仓库（目录结构、`support_models.json`、`version.json` 与示例 ZIP 模型包），见 [`model_repository_demo/`](model_repository_demo/README.md)。搭建自有模型服务器时，可参照其目录结构配置，并将 `serverBaseUrl` 指向提供 `support_models.json` 的目录。

### 使用说明

模型管理为 C++ innerkit，系统服务可通过 `MMSClient` 单例调用。使用示例：

```c++
#include "mms_client.h"
#include "mms_error_code.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

// 1. 获取客户端单例
MMSClient &client = MMSClient::GetInstance();

// 2. 构造模型信息
ModelDownloadInfo info;
info.SetName("demo_model");

// 3. 检查是否有更新
bool isUpdateAvailable = false;
int32_t ret = client.CheckUpdate(info, isUpdateAvailable);
if (ret == static_cast<int32_t>(MMSError::E_OK) && isUpdateAvailable) {
    // 4. 下载模型
    ret = client.Download(info);
}

// 5. 暂停 / 恢复 / 取消（按需）
// client.Pause(info);
// client.Resume(info);
// client.Cancel(info);

// 6. 查询安装信息
ModelDownloadInfo installInfo;
client.GetInstallInfo("demo_model", installInfo);
```

注册状态回调以监听下载进度与安装结果：

```c++
#include "mms_error_code.h"
#include "mms_model_status_callback.h"

class ModelStatusCallbackImpl : public IModelStatusCallback {
public:
    int32_t OnModelStatusChanged(int32_t error, const ModelDownloadInfo &info) override
    {
        // 根据 info.GetStatus() 与 info.GetProgress() 处理状态变更
        return static_cast<int32_t>(MMSError::E_OK);
    }
};

sptr<IModelStatusCallback> callback = sptr<ModelStatusCallbackImpl>::MakeSptr();
client.RegisterStatusCallback(info, callback);

// 不再需要时解注册回调，同时会通过 IPC 通知服务端移除其持有的回调。
client.UnregisterStatusCallback(info);
```

## 日志

服务进程名为 `dcas_service`，业务 hilog tag 为 `model_manager_service`：

```bash
hilog | grep model_manager_service
```

## 相关仓

**分布式数据管理子系统**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [security_selinux_adapter](https://gitcode.com/openharmony/security_selinux_adapter)
