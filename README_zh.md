# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_manager_service_architecture.png)

模型管理服务主要由框架层与系统服务层两部分组成：

- **框架层**：以 innerkit（C++）形式对系统服务提供接口；通过 IPC 与模型管理 SA 通信，发起模型的下载、更新、暂停/恢复等请求。
- **系统服务层**：作为独立系统服务运行，负责 SA 生命周期管理、公共事件订阅与权限校验；通过框架层的下载管理、文件管理、配置管理与鉴权管理等模块完成具体业务，并经标准化适配器接口对接差异化的下载与运行时实现。

该 SA 运行在名为 `dcas_service` 的独立进程中，并采用按需启动：其 `run-on-create` 为 `false`，开机时不会立即创建进程；当客户端首次访问 SA 66524、或收到 `usual.event.BOOT_COMPLETED` 公共事件时才启动（见 `etc/sa_profile/mms_service.json`，`etc/init/mms_service.cfg` 中以 `ondemand=true` 使能按需启动）。当服务空闲、且不存在进行中的部署、待处理的鉴权请求或排队任务时，SA 会被自动卸载，下次请求时再重新创建。

## 目录

```
/foundation/distributeddatamgr/model_manager_service
├── common                     # 公共头文件、常量与错误码
├── etc                        # 系统能力（SA）配置与 init 启动配置
├── figures                    # 架构图
├── framework                  # 框架层：下载、文件、配置、鉴权等管理模块
│   ├── common                 # 公共事件订阅
│   └── native                 # 模型管理与鉴权管理
├── interfaces                 # 对外接口
│   ├── adapter                # 下载/运行时适配器接口
│   └── innerkits              # 对系统服务提供的 C++ 接口
├── client                     # 模型管理客户端实现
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
| `DownloadByAuth(const ModelDownloadInfo &info, DownloadAuthResult authResult)` | 根据授权结果触发或取消下载 |

### 权限与接口关联

模型下载相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`、`CheckUpdate`、`Pause`、`Resume`、`Cancel`、`GetInstallInfo`、`RegisterStatusCallback`、`UnregisterStatusCallback` |
| `ohos.permission.AUTH_MODEL_DOWNLOAD` | `DownloadByCaller`、`DownloadByAuth` |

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

## 相关仓

**分布式数据管理子系统**

- [distributeddatamgr_model_manager_service](https://gitcode.com/openharmony-sig/distributeddatamgr_model_manager_service)
- [security_selinux_adapter](https://gitcode.com/openharmony/security_selinux_adapter)
