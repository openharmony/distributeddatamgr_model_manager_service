# 模型管理服务

## 简介

模型管理服务（Model Manager Service，MMS）是 OpenHarmony 分布式数据管理子系统的功能组件，以系统能力（System Ability，SA ID：66524）形式运行，为设备端 AI 业务提供模型的 HTTPS 下载、安装、更新、暂停/恢复等全生命周期管理能力。

**图 1** 模型管理服务架构图

![模型管理服务架构图](figures/model_manager_service_architecture.png)

各模块职责如下。

- **客户端层（innerkit）**
  - **`MMSClient`**：以 C++ innerkit 形式提供的客户端入口，封装“检查更新 / 下载 / 暂停 / 恢复 / 取消 / 查询安装信息 / 注册状态回调”等能力，经 IPC 与模型管理 SA 通信，本身不做具体业务。
- **系统服务层（模型管理服务）**
  - **配置管理模块（`cloud_config_manager` / `local_model_config_manager`）**：管理模型支持清单与已安装版本，选择配置后端（本地清单或内置 HTTPS 云端清单），并负责云端清单的周期性拉取与合并。
  - **文件管理模块（`model_file_manager`）**：维护模型配置、安装目录与已安装文件，校验调用状态，编排“检查更新 → 下载 → 解压安装”流程。
  - **下载管理模块（`model_download_manager`）**：排队、串行执行下载任务，处理暂停/恢复/取消，并通过回调向调用方上报下载进度与安装状态。
  - **下载接口抽象层**：对下统一的 `IModelDownloadAdapter` 能力接口，屏蔽具体下载实现差异。
  - **下载适配层**：下载能力的具体实现。服务默认使用内置 HTTPS 适配（`http_download_adapter`，基于 libcurl）；设备厂商也可通过该接口提供自己的适配 SO。
  - **权限管理**：校验调用方 token 是否持有模型下载相关权限。
  - **老化清理**：清理过期/冗余的版本目录与临时文件。
  - **DFX**：日志、异常与可维护性相关能力的横向支撑。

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
│   ├── adapter                # 下载适配接口
│   └── innerkits              # 对系统服务提供的 C++ 接口
├── client                     # 模型管理客户端实现
├── services                   # 模型管理 SA 服务实现与 IPC 接口
├── test                       # 单元测试、模糊测试与下载示例
│   ├── demo                   # 下载调用示例
│   ├── unittest               # 单元测试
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

## 接口说明

模型管理通过 `MMSClient`（单例）向系统服务提供主要能力。所有方法返回 `int32_t` 错误码：`E_OK` 表示本次调用被接受，其它值表示失败（错误码定义见 `mms_error_code.h`）。

| 接口名 | 必填字段 | 返回值 / 出参语义 |
|---|---|---|
| `CheckUpdate(ModelDownloadInfo &modelInfo, bool &isUpdateAvailable)` | `modelInfo.name` | 入参只需 `name`。检查过程中服务端会回填 `modelInfo`（候选版本 `version`、状态 `status`、包大小 `modelSize` 等）。`isUpdateAvailable` 为出参：`true` 表示同大版本内有更新的版本。 |
| `Download(const ModelDownloadInfo &info)` | `info.name` | **异步**：返回 `E_OK` 仅代表下载任务已入队，不代表下载完成；下载进度与最终结果通过 `RegisterStatusCallback` 注册的回调上报。 |
| `Pause(const ModelDownloadInfo &info)` | `info.name` | 暂停指定模型的下载，目标版本由服务端按已存清单解析，调用方无需提供 `version`。 |
| `Resume(const ModelDownloadInfo &info)` | `info.name` | 恢复已暂停的下载，同样只需 `name`。 |
| `Cancel(const ModelDownloadInfo &info)` | `info.name` | 取消下载并清理该任务的暂存文件。 |
| `GetInstallInfo(const std::string &modelName, ModelDownloadInfo &info)` | `modelName`（独立字符串参数） | `info` 为出参，服务端回填已安装版本 `version`、状态 `status`、安装路径 `path`、进度等。 |
| `RegisterStatusCallback(const ModelDownloadInfo &info, const sptr<IModelStatusCallback> &statusCallback)` | `info.name`、`statusCallback`（非空） | 注册后，该模型的下载/安装状态变更会回调 `statusCallback`。 |
| `UnregisterStatusCallback(const ModelDownloadInfo &info)` | `info.name` | 移除该模型在当前调用方名下注册的状态回调；服务端同步删除其持有的回调引用。 |

> `ModelDownloadInfo` 含 `name / path / version / status / isEnabled / progress / modelSize / extParam` 共 8 个字段。调用上述接口时调用方只需按“必填字段”列填写，其余字段由服务端解析或回填，不必预置。

## 权限与授权

模型下载相关接口受系统权限保护，服务端在执行前会校验调用方 token 是否持有对应权限：

| 权限 | 关联接口 |
|---|---|
| `ohos.permission.DCAS_OTA_PERMISSION` | `Download`、`CheckUpdate`、`Pause`、`Resume`、`Cancel`、`GetInstallInfo`、`RegisterStatusCallback`、`UnregisterStatusCallback` |

## 模型服务器对接规范

本节是**服务端目录格式契约**：任何模型服务器按此结构提供文件即可被服务消费。

### 设备侧服务器描述文件

服务器基础地址保存在随镜像下发的只读文件中：

- 设备路径：`/system/etc/cloud_config/mms_cloud_server.json`
- 组件内源文件：`etc/cloud_config/mms_cloud_server.json`

```json
{
  "serverBaseUrl": "https://example.com/model_server/"
}
```

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `serverBaseUrl` | string | 是 | 所有资源地址拼接的基础 URL。末尾 `/` 可省略：设备侧读取时会**统一补成以 `/` 结尾**（若末尾不是 `/` 则追加一个），再按相对路径拼接，因此填不填末尾 `/` 效果相同。 |

其余地址都基于它按路径拼接：

```
<serverBaseUrl>support_models.json
<serverBaseUrl>models/<modelName>/v<major>/version.json
<serverBaseUrl>models/<modelName>/v<major>/<modelName>.zip
```

例如基础地址为 `https://example.com/model_server/`、模型 `ml_face_isface` 的大版本 1 时，实际请求地址为：

```
https://example.com/model_server/support_models.json
https://example.com/model_server/models/ml_face_isface/v1/version.json
https://example.com/model_server/models/ml_face_isface/v1/ml_face_isface.zip
```

### 服务器目录格式

```
support_models.json                          # 支持清单（根目录唯一一份）
models/
└── <modelName>/
    └── v<major>/                            # 每个大版本一个目录
        ├── <modelName>.zip                  # 模型包
        └── version.json                     # 本次发布的描述文件
```

对应上面的样例，服务器上的目录结构为：

```
model_server/
├── support_models.json
└── models/
    └── ml_face_isface/
        ├── v1/
        │   ├── version.json                 # versionCode 为 v1.2.0
        │   └── ml_face_isface.zip
        └── v2/
            ├── version.json                 # versionCode 为 v2.0.0
            └── ml_face_isface.zip
```

- `<modelName>` 在各处必须一致：目录名、ZIP 文件名、ZIP 内唯一成员名，以及 JSON 中的 `modelName`。
- **每个大版本一个目录**（`v1`、`v2`……）。每个大版本目录只发布该大版本的**最新版本**，不按次/修订版本建目录，也没有历史保留要求。
- 版本号规范格式为三段 `v<major>.<minor>.<patch>`；两段写法 `v<major>.<minor>` 也可接受，此时修订版本按 `0` 处理（版本格式细节见下文「版本与更新规则」）。

### `support_models.json`

服务地址为 `<serverBaseUrl>support_models.json`。

```json
{
  "modellist": [
    {
      "modelName": "ml_face_isface",
      "enable": true,
      "supportVersions": ["v1.2.0", "v2.0.0"],
      "updateType": "HTTPS"
    }
  ]
}
```

顶层字段：

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `modellist` | array | 是 | 支持的模型条目列表。 |

每个条目只消费以下字段：

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `modelName` | string | 是 | 唯一模型标识，非空，用于所有路径。名称缺失/非法的条目会被跳过。 |
| `enable` | bool | 是 | `true` 表示模型可用、支持下载；`false` 表示模型不可用、不支持下载。 |
| `supportVersions` | string[] | 是 | 可发布版本列表。每个版本串接受三段 `v<major>.<minor>.<patch>` 或两段 `v<major>.<minor>`（两段按 patch=0 处理）；格式错误的版本串会被忽略。**同一大版本列出多个版本时不报错**，设备选择其中版本号最大的一个（先比 minor、再比 patch）；建议但不强制每个大版本只列一个最新版本。 |
| `updateType` | string | 是 | 必须为 `"HTTPS"`，其它取值的条目会被忽略。 |

### `version.json`

地址为 `<serverBaseUrl>models/<modelName>/v<major>/version.json`，描述该目录中发布的确切构建。

```json
{
  "modelType": "MSL",
  "versionCode": "v1.2.0",
  "checksum": "173acbe4d2923beb485adda152ea097df7e863b60ff75360e60e0973941128d6",
  "packageSize": 152
}
```

| 字段 | 类型 | 是否必填 | 说明 |
| --- | --- | --- | --- |
| `modelType` | string | 是 | 模型格式。当前仅支持 `"MSL"`，缺失或为其它值时该版本不可用。 |
| `versionCode` | string | 是 | 模型包的确切版本，接受三段 `v<major>.<minor>.<patch>` 或两段 `v<major>.<minor>`（两段按 patch=0 处理）。 |
| `checksum` | string | **生产环境必填** | 整个 ZIP 的 SHA-256，小写十六进制串；设备据此校验下载字节。缺失/为空时设备会**跳过完整性校验**，下载到损坏或被篡改的包也无法识别，因此生产环境必须提供；仅允许在受控的调试环境留空。 |
| `packageSize` | number | 建议填写 | ZIP 大小（字节，非负整数），用于展示与空间预估；缺失不影响下载。 |

### 模型包

- ZIP 内只包含**一个文件，文件名恰好为 `<modelName>` 且无扩展名**（例如 `ml_face_isface`）。
- 安装路径中版本号的 `.` 替换为 `_`，即解压到 `models/<modelName>/v<major>_<minor>_<patch>/`。

### 版本与更新规则

版本号格式为 `主版本.次版本.修订版本`（`v<major>.<minor>.<patch>`），各字段含义如下：

- **主版本（major）**：模型架构发生重大变化。新版本与旧版本**互不兼容**，同大版本这一兼容前提不再成立。
- **次版本（minor）**：模型增加新功能、进行微调或增加超参数等。**新版本兼容旧版本**（同大版本内）。
- **修订版本（patch）**：修复模型的细微 bug。**新版本兼容旧版本**（同大版本内）。

即：**相同主版本之间，较新的 minor/patch 版本兼容较旧版本；主版本不同则不保证兼容。**

- 规范版本格式为 `v<major>.<minor>.<patch>`（如 `v1.2.0`）；两段写法 `v<major>.<minor>` 按 patch=0 处理；从未安装的模型表示为 `v0.0.0`。
- 从 `supportVersions` 选择目标版本：
  - **未安装**：选择全局最新版本（先比 major，再 minor，再 patch），允许下载更高大版本。
  - **已安装在大版本 N**：检查更新时只在大版本 N 内选择最新版本；次版本或修订版本任一更大都算更新，不自动跨大版本升级。
- 支持清单拉取受 **24h 节流**约束：
  - 周期性/触发式拉取在任意 24h 内至多发生一次；未到间隔时使用当前本地清单继续本次判断。
  - **首次初始化**时若本地清单缺失，会强制立即拉取一次（不受 24h 限制）。
  - **Wi-Fi 重连**时会尝试补拉，但**不绕过 24h 节流**：若此前已成功拉取过且未到 24h 间隔，本次补拉被跳过（日志记为 `not due`）；若此前从未拉取成功，则借重连机会立即重试。
  - 拉取失败时使用当前本地清单继续本次判断。
- 已安装版本与上次拉取时间戳保存在设备 Preference 中，刷新时予以保留。
- 从支持清单中移除的模型在本地保留，不再收到更新。

## 使用说明

模型管理为 C++ innerkit，系统服务可通过 `MMSClient` 单例调用。使用示例：

```c++
#include "mms_client.h"
#include "mms_error_code.h"
#include "model_download_info.h"

using namespace OHOS::ModelManagerService;

// 1. 获取客户端单例
MMSClient &client = MMSClient::GetInstance();

// 2. 构造模型信息（只需填 name）
ModelDownloadInfo info;
info.SetName("demo_model");

// 3. 检查是否有更新（CheckUpdate 为同步调用）
bool isUpdateAvailable = false;
int32_t ret = client.CheckUpdate(info, isUpdateAvailable);
if (ret == static_cast<int32_t>(MMSError::E_OK) && isUpdateAvailable) {
    // 4. 触发下载：Download 是异步接口，E_OK 只代表任务已入队，
    //    后续进度与结果通过状态回调接收，此处不会阻塞到下载完成。
    ret = client.Download(info);
}

// 5. 暂停 / 恢复 / 取消（按需，同样只需填 name）
// client.Pause(info);
// client.Resume(info);
// client.Cancel(info);

// 6. 查询安装信息（installInfo 为出参，由服务端回填）
ModelDownloadInfo installInfo;
client.GetInstallInfo("demo_model", installInfo);
```

注册状态回调以监听下载进度与安装结果：

```c++
#include "refbase.h"                  // sptr / MakeSptr 所在头文件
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

// sptr 是 OpenHarmony 的引用计数智能指针（来自 refbase.h）。
// 回调对象必须保持常驻：需由调用方持有一个长期有效的 sptr 成员，
// 不要写成函数内的局部变量后立即返回，否则对象被回收后将收不到状态。
sptr<IModelStatusCallback> callback = sptr<ModelStatusCallbackImpl>::MakeSptr();
client.RegisterStatusCallback(info, callback);

// 不再需要时解注册回调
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
