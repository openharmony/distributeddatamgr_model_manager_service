# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的下载、安装、更新、暂停/恢复、鉴权及运行等全生命周期管理能力，支持仅 Wi-Fi、Wi-Fi 与蜂窝网络等多种网络策略，并支持多用户与用户切换场景。

**图 1** 模型管理服务架构图

![模型管理服务架构图](https://raw.gitcode.com/user-images/assets/11171055/882f1515-95d2-4de3-bb02-42a304fbf684/image.png '模型管理服务架构图')

模型管理服务主要由模型管理客户端与模型管理服务端两部分组成：

- **模型管理客户端**：以 innerkit（C++）形式对系统服务和应用提供北向接口，负责代理管理、接口封装与状态回调分发；通过 IPC 与模型管理 SA 通信，发起模型的下载、更新、暂停/恢复、鉴权等请求，并通过定时任务周期性检查模型更新。
- **模型管理服务端（SA）**：作为独立系统服务运行，负责 SA 生命周期管理、公共事件（亮灭屏、网络状态、用户切换）订阅与权限校验；通过框架层的下载管理、文件管理、配置管理与鉴权管理等模块完成具体业务，并经标准化适配器接口对接差异化的下载与运行时实现。

## 目录

```
/foundation/distributeddatamgr/model_manager_service
├── common                     # 公共头文件、常量与错误码
├── etc                        # 系统能力（SA）配置与 init 启动配置
├── framework                  # 框架层：下载、文件、配置、鉴权等管理模块
│   ├── common                 # 公共事件订阅
│   └── native                 # 模型管理与鉴权管理
├── interfaces                 # 对外接口
│   ├── adapter                # 下载/运行时适配器接口
│   └── innerkits              # 对系统服务提供的 C++ 接口
├── client                     # 模型管理客户端实现（libmms_client.z.so）
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── test                       # 单元测试与模糊测试
│   ├── unittest               # 单元测试（client / model_manager）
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

> 说明：`model_manager_service` / `model_manager_service_test` 并不是字面意义上的 GN target，`hb` 会根据 `bundle.json` 解析——部件目标聚合 `component.build.sub_component`，测试目标聚合 `component.build.test`（即 `unittest` 与 `fuzztest` 分组）。

编译产物中客户端库为 `libmms_client.z.so`；单元测试二进制输出到 `tests/unittest/model_manager_service/client/` 与 `tests/unittest/model_manager_service/deployment/` 目录下。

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
| `DownloadByCaller(const ModelDownloadInfo &info, int32_t callerPid, uint32_t callerTokenId)` | 由鉴权弹窗代表调用方发起鉴权下载 |
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | 根据鉴权结果继续或终止下载 |

模型在其生命周期中的主要状态（`ModelStatus`）包括：`UNDOWNLOADED`（未下载）、`DOWNLOADING`（下载中）、`DOWNLOAD_PAUSED`（已暂停）、`DOWNLOAD_FAILED`（下载失败）、`COPYING`（拷贝中）、`INSTALLING`（安装中）、`WAITING_AUTH`（等待鉴权）、`NEED_UPDATE`（待更新）、`READY`（就绪），以及运行态 `UNLOADED`/`LOADING`/`LOADED`/`RUNNING`/`UNLOADING`。

相关接口受系统权限保护，主要权限包括：`ohos.permission.DCAS_OTA_PERMISSION`（下载/更新等 OTA 能力）、`ohos.permission.AUTH_MODEL_DOWNLOAD`（鉴权下载）与 `ohos.permission.DCAS_RUN_MODEL`（运行模型）。

### 使用说明

模型管理为 C++ innerkit，系统服务可通过 `MMSClient` 单例调用。使用示例：

```c++
#include "mms_client.h"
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
```

## 相关仓

**分布式数据管理子系统**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [security_selinux_adapter](https://gitcode.com/openharmony/security_selinux_adapter)
