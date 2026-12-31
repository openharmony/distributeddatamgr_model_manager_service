# 01 Architecture Overview

> 依据：`openharmony/distributeddatamgr_model_manager_service` master `ca07a1c`（2026-12-30，已合入 PR !71）叠加 PR !80（`e3a2809`）。
> 本文所有结论均来自仓库内的代码、头文件与构建配置；标注「独立仓」的内容不在本仓内，仅作为边界说明；标注「!80」的内容只在 PR !80 中成立。

## 1. 定位

模型管理服务（Model Manager Service，MMS）是分布式数据管理子系统的部件 `model_manager_service`，
以系统能力 **SA 66524** 运行在独立进程 `dcas_service` 中，为设备端 AI 业务提供模型的
**下载、安装、更新、暂停/恢复/取消、鉴权、清理、老化清理、使用遥测与运行时加载推理**能力。

解决三个问题：

| 场景 | 说明 |
|---|---|
| 按需下载 | 系统镜像不预置 AI 模型，业务按需从云端拉取，减小镜像体积 |
| 模型更新 | 已安装模型无需升级系统版本即可从云端更新 |
| 清理与老化 | 业务通过 `CleanModel` 主动删除模型；长期不使用的已安装模型由老化扫描自动清理 |

## 2. 部署形态

```
┌──────────────────────────────────────────────────────────────────────────┐
│ 应用进程（仅系统应用 / 系统服务）                                            │
│   ArkTS  @ohos.data.modelManager  (import from '@kit.ModelManagerSystemKit')│
│     ├─ sdk/ets  ANI 桥 (modelManager_ani.z → ohos.data.modelManager.impl)     │
│     └─ sdk/napi  NAPI 模块 data.modelManager                                  │
│           └─ client/  MMSClient 单例 ── MmsManager ── proxy ──┐             │
│   原生 C++ 调用方 ────────────────────────────────────────────┤ IPC (Binder)│
└──────────────────────────────────────────────────────────────┼─────────────┘
                                                                ▼
┌────────────────────────────────────────────────────────────────────────────┐
│ 进程 dcas_service（sa_main 宿主，uid dcas_service，按需拉起，SELinux dcas_service）│
│  services/  ModelManagerService (SA 入口：初始化 / 权限校验 / IPC 分派 / 保活)      │
│             ServiceCallbackManager (按调用方 PID 管理状态回调)                  │
│  framework/native/                                                            │
│    model_manager/          ModelFileManager      → 请求编排、落盘、通知、清理      │
│                            ModelDownloadManager  → 下载调度（槽位 + 队列 + 网络门控）│
│                            ModelStatusManager    → 状态持久化与合法迁移表           │
│                            ModelConfigManager    → 清单门面（本地 / 云端）           │
│    model_auth_manager/     ModelAuthManager      → 用户授权弹窗、授权文件、内存缓存    │
│    model_aging_manager/    ModelAgingManager     → 老化扫描删除；ModelLockGuard     │
│    model_telemetry_manager/ ModelTelemetryManager → 使用记录缓存、HiSysEvent 上报   │
│                              ModelInstallSizeStore / LastUsedTimeStore             │
│    model_utils/            版本解析、XML 解析、Preference 封装                     │
│  framework/common/        网络状态、公共事件（网络变化、用户切换）订阅                 │
│  utils/                   文件、ZIP、SHA-256、定时器、SO 加载、RDB、日志               │
└───────────────┬──────────────────────────────────────────┬───────────────────────┘
                │ dlopen（服务启动时）                        │ dlopen（有运行时请求到来时才加载）
                ▼                                           ▼
   libmms_download_adapter.z.so                  libmms_runtime_extend.z.so
   IModelDownloadAdapter（独立仓）                IModelRuntimeExtend（独立部件，不在本仓）
                │
                ▼ HTTPS
        云端模型仓（MMS_Model_Repository）
```

### 2.1 关键运行事实

| 项 | 值 | 来源 |
|---|---|---|
| 部件 / 子系统 | `model_manager_service` / `distributeddatamgr` | `bundle.json` |
| SA ID | 66524 | `services/src/model_manager_service.cpp` |
| 进程 / 宿主 | `dcas_service` / `/system/bin/sa_main` | `etc/sa_profile/dcas_service.json` |
| 服务库 | `libmms_service.z.so` | 同上 |
| 加载方式 | `ondemand: true`，`run-on-create: false`，开机公共事件拉起 | `etc/sa_profile/dcas_service.json`、`etc/init/dcas_service.cfg` |
| SELinux 域 | `u:r:dcas_service:s0` | `etc/init/dcas_service.cfg` |
| 数据目录 | `/data/service/el1/public/dcas_service/`（`models/`、`auth/` 由 `dcas_service.cfg` 创建；`preference_xml/` 由偏好文件封装创建） | `common/include/common.h`、`etc/init/dcas_service.cfg`、`framework/native/model_utils/src/preference_manager.cpp` |
| 空闲退出 | 每次收到请求后重新计时，30 秒内没有请求且不满足保活条件时自行卸载 | `utils/src/mms_ffrt.cpp`（`DELAY_TIME = 30 * 1000`） |
| 服务端权限 | 下载、查询、回调类：`ohos.permission.AUTH_MODEL_DOWNLOAD`，或历史权限 `ohos.permission.DCAS_OTA_PERMISSION`（此时调用方必须是 native 进程或系统应用）<br>授权类（`DownloadByCaller`、`DownloadByAuth`，以及 !80 起的 `GetModelList`）：仅 `AUTH_MODEL_DOWNLOAD`，不回退历史权限<br>清理类：`ohos.permission.DELETE_MODEL_FILE`<br>运行时类：`ohos.permission.DCAS_RUN_MODEL` | `common/include/common.h`、`services/src/model_manager_service.cpp` |
| 应用侧权限 | 下载、查询、授权类接口需要 `AUTH_MODEL_DOWNLOAD`；`cleanModel` 需要 `DELETE_MODEL_FILE`；只允许系统应用在指定设备类型上调用 | `sdk/napi`、`sdk/ets` |

**进程自身权限**（`etc/init/dcas_service.cfg`）：`PLUGIN_UPDATE`、`CLOUD_ROM_UPDATE`、`INTERNET`、
`GET_WIFI_INFO`、`GET_NETWORK_INFO`、`MANAGE_LOCAL_ACCOUNTS`、`INTERACT_ACROSS_LOCAL_ACCOUNTS`、
`GET_LOCAL_ACCOUNT_IDENTIFIERS`；附加组 `system`、`shell`。

**保活条件**（`ModelManagerService::OnStart` 注入的检查函数）：有待处理的授权请求、有模型正在下载、有模型处于部署中的状态（`DOWNLOADING` / `COPYING` / `INSTALLING` / `COMPILING` / `DELETING`），三者任一成立时不在空闲时卸载。

> 注意：仓库里同时存在 `etc/init/dcas_service.rc`（`user system`、非按需启动），但
> `etc/init/BUILD.gn` 只安装 `dcas_service.cfg`，`.rc` 不参与构建，两者内容不一致，以 `.cfg` 为准。

## 3. 构建产物与依赖方向

| target | 产物 | 内容 |
|---|---|---|
| `interfaces/adapter:mms_adapter_interface` | `mms_adapter_interface` | 供适配器仓使用的 stub / proxy；接口头文件 |
| `utils:mms_common` | `libmms_common.z.so` | FFRT 定时器、文件、samgr 工具、Preference |
| `utils:mms_utils` | `libmms_utils.z.so` | SO 加载、SHA-256、ZIP、时间服务定时器、网络与公共事件、RDB |
| `services:mms_service` | `libmms_service.z.so` | SA 实现，链接 framework 全部模块 |
| `client:mms_client` | `libmms_client.z.so` | 客户端 SDK（`innerapi_tags = ["platformsdk"]`） |
| `sdk/napi:modelmanager_napi` | 模块 `data.modelManager` | NAPI 桥 |
| `sdk/ets/modelManager:modelManager_ani` | `modelManager_ani.z.so` | ANI 桥 |
| `sdk/ets/modelManager:modelManager` | `modelManager.abc` | ArkTS 声明 |

**依赖方向必须单向**：`services → framework → utils → interfaces/common`。
`framework` 与 `utils` 不得反向依赖 `services`；`client` 与 `sdk` 不得依赖任何服务端实现。

编译选项：各标准系统 target 的 `cflags_cc` 为 `-Oz -fdata-sections -ffunction-sections`，服务库额外加 `-fvisibility=hidden -fvisibility-inlines-hidden`，并开启 ubsan、边界检查和 CFI。仓库的 GN 文件里没有写 `-fno-exceptions`，也没有写 `-std=c++17`（只有 `lite_adapter/BUILD.gn` 写了），这两项由 OpenHarmony 的全局编译配置决定；仓内代码按「不使用异常」编写（没有 `try` / `catch`）。

**两个运行时加载的扩展**（都不在本仓，只通过 `interfaces/adapter` 的纯虚接口与 C 风格工厂符号耦合）：

| SO | 加载时机 | 工厂符号 | 接口 |
|---|---|---|---|
| `libmms_download_adapter.z.so` | SA `Init()`；找不到 SO 或符号只打告警，服务照常启动，但所有下载都会失败 | `CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter` | `IModelDownloadAdapter` |
| `libmms_runtime_extend.z.so` | 收到 `LoadModel` 或编译请求时才加载，只尝试加载一次 | `CreateModelRuntimeAdapter` / `DestroyModelRuntimeAdapter` | `IModelRuntimeExtend` |

卸载时不调用 `dlclose`，只把句柄置空（`MmsExtendLoader::UnloadSo`）：扩展的单例比 SO 的卸载活得久，`dlclose` 会让迟到的回调跳到已卸载的代码上。

> 工厂符号串、SO 文件名、`model_download_types.h` 的结构体布局共同构成 **ABI 契约**。
> 修改其中任何一项都必须同步适配器仓，并保持向后兼容。

## 4. 请求主链路

### 4.1 下载类请求

```
IPC 入口 ModelManagerService::Xxx           services/src/model_manager_service.cpp
   ├─ isInitialized_ 检查                      未初始化 → E_NOT_INIT
   ├─ VerifyXxxPermission()                    见 02 第 2.2 节的权限矩阵
   └─ ModelFileManager::Xxx                    framework/.../model_file_manager.cpp
        ├─ CheckModelInfoAndState              模型是否受支持；状态是否允许操作
        ├─ PrepareDownloadAndStart（下载）
        │    ├─ 版本检测 / 路径解析 / 磁盘空间预检
        │    ├─ CheckDownloadAuth              蜂窝网络是否需要用户授权
        │    │    └─ ModelAuthManager::RequestAuthViaDialog   拉起弹窗，回调 MANAGE_E_WAITING_AUTH
        │    └─ StartDownloadOrResume          新下载或断点续传
        └─ ModelDownloadManager::Download / Pause / Resume / Cancel
             ├─ AddTaskToQueue → downloadQueue_ / pendingDownloadQueue_
             ├─ ExecuteNextDownload → TakeNextRunnableTask → LaunchDownloadTask
             │       占槽，状态置 DOWNLOADING，调用 downloadAdapter_->Download
             └─ 下载结束 → ProcessDownloadOver → 释放槽位 → 调度下一个任务

适配器异步回调（任意线程、任意时机）
   ModelDownloadManager::DownloadCallback
     ├─ 模型已不在队列中：只有 DOWNLOAD_CANCEL 继续处理，其余忽略
     ├─ DispatchUpgradeStatus                按 ModelUpgradeStatus 分派
     └─ ModelFileManager::DownLoadCallback   状态迁移、安装落盘、遥测
          └─ NotifyDownloadStatusToBusiness → StartTimer(1ms) → ServiceCallbackManager → 客户端
```

对业务的通知一律异步：`NotifyDownloadStatusToBusiness` 用 `MMSTimer::StartTimer` 延迟 1 毫秒后再调用业务的 `OnModelStatusChanged`，不在业务请求的调用栈里回调。

### 4.2 运行时请求

```
LoadModel(modelName, MmsModelRuntimeConfig)
  → GetInstalledModelPath(modelName, config.modelFile_, …)   为空 → MANAGE_E_MODEL_TYPE_NOT_FOUND
  → runtimeExtend->LoadModelInstance(modelName, path, devices_[0], modelType)
RunModel(modelName, input[][], output[][])        或      RunModel(modelName, inFd, inSize, outFd, outSize)
  → runtimeExtend->RunModelInstance / RunModelInstanceWithFd   fd 版在所有分支关闭传入的 fd
UnloadModel(modelName) → runtimeExtend->UnloadModelInstance
```

运行时扩展为空（SO 没有加载成功）时，三个接口都返回 `E_NULL_POINTER`。

## 5. 下载调度模型（`ModelDownloadManager`）

### 5.1 数据结构

| 成员 | 类型 | 含义 | 保护锁 |
|---|---|---|---|
| `activeDownloads_` | `map<string, DownloadingTask>` | 在途槽位。**下载和安装全程占槽**，上限为编译期常量 `MMS_MAX_CONCURRENT_DOWNLOADS`（代码默认 1，可用编译宏覆盖，不能运行时配置）。`DownloadingTask::networkTransferActive` 标记任务是否仍处于依赖网络的传输阶段 | `mapMutex_` |
| `downloadQueue_` | `deque<pair<string, ModelConfig>>` | 可直接下载的任务，FIFO；同名任务已在队列时只刷新配置，不改变位置 | `mapMutex_` |
| `pendingDownloadQueue_` | 同上 | 暂不满足条件的任务（网络不满足、蜂窝网络未授权、启动失败回滚） | `mapMutex_` |
| `userPausedModels_` | `set<string>` | 业务调用 `Pause` 暂停的模型，网络恢复时**不会**被自动重新入队 | `mapMutex_` |
| `networkPausedModels_` | `set<string>` | 服务因网络或授权变化自行暂停、并且已经通知过业务的模型；之后适配器上报的暂停只做确认，不再通知 | `mapMutex_` |
| `isScheduling_` / `rescheduleRequested_` | `bool` | 调度循环的重入保护：调度过程中再次触发调度时只置位，由当前这轮再扫一遍 | `mapMutex_` |
| `mapMutex_` | `recursive_mutex` | 保护以上全部容器和标志 | — |
| `cbMutex_` | `mutex`（不可重入） | 保护三个注入的函数对象：`downloadCallback_`（业务通知）、`statusRestoredCallback_`（取消后状态恢复的通知）、`authCheckFunc_`（蜂窝授权检查） | — |
| `downloadAdapter_` | 裸指针 | 由 `MmsExtendLoader` 提供的下载后端 | 无锁 |

### 5.2 调度流程

| 函数 | 职责 |
|---|---|
| `Download(config)` | 清除该模型的业务暂停标记，放入 `downloadQueue_`，然后调用 `ExecuteNextDownload` |
| `ExecuteNextDownload()` | 循环：`TakeNextRunnableTask` 取到一个可运行任务，就在锁外调用 `LaunchDownloadTask`，直到取不到为止；返回最后一次启动的结果。被重入时直接返回 `E_OK`，并让当前这轮再扫一遍 |
| `TakeNextRunnableTask(config&)` | 达到并发上限或队列为空时返回 false。队头任务网络不满足或蜂窝未授权时，移到 `pendingDownloadQueue_` 并继续看下一个 |
| `LaunchDownloadTask(config)` | 占槽、清除网络暂停标记、状态置 `DOWNLOADING`，然后调用 `ExecuteDownloadModel` |
| `ExecuteDownloadModel` | 按当前状态分派：`COPYING` / `INSTALLING` 时丢弃本次请求；`COPY_FAILED` 时起定时器重试拷贝；`INSTALL_FAILED` 时起定时器重试安装；否则做启动阶段的网络门控后调用 `downloadAdapter_->Download` |
| `HandleLaunchFailure` | 适配器拒绝：按 `DOWNLOAD_FAILED` 走结束流程。其余失败：释放槽位，任务转入 pending，状态置 `UNDOWNLOADED` |
| `ProcessDownloadOver` | 终态的统一出口：释放槽位 → 通知业务 → 起 1 毫秒定时器调度下一个任务 |

### 5.3 槽位生命周期

| 退出路径 | 释放方式 |
|---|---|
| 终态回调（失败、安装成功、安装失败、拷贝失败、未知状态） | `ProcessDownloadOver` |
| 引擎上报取消 | `ProcessDownloadCancel` |
| 引擎上报 `NO_UPDATE` | `ProcessNoUpdateStatus` |
| 服务已自行暂停，引擎随后确认暂停 | `ProcessPauseReport` → `FinishDownloadReport` |
| 网络暂停或网络策略变更时，后端拒绝暂停请求 | `PauseTaskForNetwork` / `ApplyNetworkPolicy` 直接释放 |
| 启动阶段的同步失败 | `HandleLaunchFailure` |
| 安装结束（成功或失败） | `InstallModel` |
| 业务取消处于暂停或失败状态的任务 | `Cancel` |
| 拷贝失败 | `CopyModel` → `ProcessDownloadOver` |

**不变量**：

1. 任何进入 `activeDownloads_` 的任务，在**每一条**退出路径上都必须释放槽位，否则并发能力永久下降。
2. 适配器回调可能在任务释放之后迟到。处理前用 `FindDownloadConfig` 确认任务仍在槽位或队列中；不在时只有取消结果继续处理。
3. 每个模型的调度定时器名必须包含模型名（`ExecuteNextDownload_<模型名>`），否则并发任务的定时器会互相覆盖。
4. 业务回调不能在持有 `mapMutex_` 时运行（`ReportNetworkPauses` 在锁外调用）。网络事件路径上的 `ExecuteNextDownload` 也在锁外调用；`ApplyNetworkPolicy` 是例外，它在持锁状态下调用适配器的 `Pause` 和 `ExecuteNextDownload`（`mapMutex_` 是递归锁，不会死锁，但适配器代码会在锁内执行）。

### 5.4 网络门控与暂停

| 判定 | 规则 |
|---|---|
| `CheckNetworkState(NETWORK_ONLY_WIFI)` | 当前默认网络不是 Wi-Fi → `E_WLAN_UNAVAILABLE`；是 Wi-Fi 但 WLAN 自动下载开关关闭 → `E_WLAN_SWITCH_CLOSE` |
| `CheckNetworkState(NETWORK_WIFI_AND_CELLULAR)` | 完全没有网络 → `E_NETWORK_UNAVAILABLE` |
| `CheckNetworkState(NETWORK_ONLY_WIFI_AUTH)` | 与 `NETWORK_ONLY_WIFI` 的非 Wi-Fi 分支相同，但**不检查** WLAN 自动下载开关（这是 `AUTHORIZED_WLAN` 专用的取值） |
| 调度阶段 | 所有类型都按 `config.network` 调用 `CheckNetworkState`；`NETWORK_WIFI_AND_CELLULAR` 的任务还要求蜂窝授权有效（`authCheckFunc_`） |
| 启动阶段 | `HTTPS` 模型额外要求当前网络确实是 Wi-Fi；`PLUGIN` / `CLOUD_ROM` 仅当 `network != NETWORK_WIFI_AND_CELLULAR` 时再检查一次。不满足返回 `E_WLAN_UNAVAILABLE` |

事件处理（`ModelDownloadManager` 通过 `MmsCommonEventManager` 接收的三类事件；网络可用和断开来自 `NetworkManager` 的 NetConn 回调，用户切换来自公共事件订阅）：

| 事件 | 处理 | 通知业务的错误码 |
|---|---|---|
| 网络可用或网络类型变化 | 正在传输且当前网络不再满足 `config.network` 的任务被暂停并转入 pending；随后尝试把 pending 中已满足条件的任务移回 `downloadQueue_` | `CheckNetworkState` 的返回值 |
| 网络断开 | 所有正在传输的任务被暂停并转入 pending | 仅 Wi-Fi 模型：`E_WLAN_UNAVAILABLE`；允许蜂窝的模型：`E_NETWORK_UNAVAILABLE` |
| 用户切换 | 允许蜂窝的模型如果新用户没有授权，被暂停并转入 pending | `MANAGE_E_USER_SWITCH_PAUSED` |

**只回调一次的规则**：服务因网络主动暂停任务时，把模型名记入 `networkPausedModels_` 并立即通知业务。之后适配器上报 `DOWNLOAD_PAUSE` 时，`ProcessPauseReport` 发现模型在 `networkPausedModels_` 中，就只做收尾，不再通知。业务自己调用 `Pause` 造成的暂停不经这条路径，仍由适配器上报的暂停通知业务，错误码为 `E_OK`。

**`pauseErr`**：适配器上报暂停时可以附带暂停原因（`MMSError`）。服务判断不出暂停原因、并且当前网络已经满足时，用 `pauseErr` 作为通知业务的错误码；它不是网络类错误码时通知 `E_OK`。适配器适配层需要同步填充这个字段。

### 5.5 取消的行为

| 取消时的状态 | 处理 | 是否通知业务 |
|---|---|---|
| `DOWNLOADING` | 调用适配器取消；引擎随后上报取消结果，服务在 `ProcessDownloadCancel` 中收尾 | 由引擎上报触发 |
| `DOWNLOAD_PAUSED` / `DOWNLOAD_FAILED` | 引擎不上报。取消接口直接恢复状态：仍有已安装版本 → `READY`，否则 → `UNDOWNLOADED`；释放槽位 | 状态有变化时回调一次，错误码为 `E_OK` |
| `COPY_FAILED` / `INSTALL_FAILED` | 删除本次下载的模型包和暂存记录，恢复状态 | 同上 |
| `WAITING_AUTH` | 拒绝，返回 `MANAGE_E_MODEL_INVALID_STATUS`。代码中有这个分支，但服务端不会把模型置为 `WAITING_AUTH`，实际不可达；等待授权的下载通过提交拒绝授权来取消 | 无 |
| `INSTALLING` / `COPYING` / `COMPILING` / `DELETING` / `UNKNOWN` | 拒绝，返回 `MANAGE_E_MODEL_INVALID_STATUS` | 无 |
| 其余状态（`READY`、`UNDOWNLOADED`、`NEED_UPDATE` 等） | 不做任何事，返回 `E_OK` | 无 |

恢复出的 `READY` 只表示已安装版本可用，不触发「安装完成」的处理（不重新落盘、不记遥测）。这条通知走独立的 `statusRestoredCallback_`。

服务重启后取消：目标版本为空时先重新查询版本；非 HTTPS 模型在向引擎发取消请求前重新登记引擎回调。

### 5.6 定时器

服务端和客户端使用两套不同的定时器：

| | `MMSTimer`（服务端，`utils/src/mms_ffrt.cpp`） | `MmsScheduledTimer`（客户端，`utils/src/mms_scheduled_timer.cpp`） |
|---|---|---|
| 实现 | FFRT 延时队列 | 系统时间服务（`TimeServiceClient`），单次、按墙钟时间触发 |
| 延时范围 | 0 ~ 300 000 毫秒 | 1 毫秒 ~ 24 小时 |
| 同名定时器 | 先取消旧任务，再用新任务覆盖 | 先销毁旧定时器；销毁失败则返回 `E_DESTROY_TIMER_FAILED`，不创建新定时器 |
| 未找到时取消 | `E_TIMER_TASK_NOT_FOUND` | 同左 |
| 用途 | SA 延迟卸载、业务状态通知、下载调度、旧文件清理 | 客户端的更新检查和自动恢复 |

`MMSTimer::DelayUnloadSA()` 每次调用都会取消并重设名为 `mms_unload_task` 的定时器（30 秒）。到时后先执行保活检查，返回 true 则重新计时，否则卸载 SA。每个 IPC 入口都会通过 `CallbackEnter` 调用它。

服务端定时器名：

| 名称 | 用途 | 延时 |
|---|---|---|
| `mms_unload_task` | SA 空闲卸载 | 30 秒 |
| `ModelStatusChange` | 向业务推送状态 | 1 毫秒 |
| `authToDownload` | 用户同意后开始下载 | 1 毫秒 |
| `auth_disconnect_<请求键>` | 弹窗断开后的清理 | 1 毫秒 |
| `ExecuteNextDownload_<模型名>` | 下载结束后调度下一个任务 | 1 毫秒 |
| `<模型名>` | `COPY_FAILED` 重试拷贝、`INSTALL_FAILED` 重试安装 | 1 毫秒 |
| `CleanUpOldFiles` | 删除旧版本目录 | 10 秒 |
| `RetriggerCompile` | 服务启动后异步重触发编译 | 1 毫秒 |
| `StartupRefresh` | 服务启动后异步回填安装大小（仅 PLUGIN 模型） | 1 毫秒 |

master 上还有一个启动时检测全部 PLUGIN 模型更新的定时器 `CheckAllModelsUpdate`，!80 移除了它。

### 5.7 三条更新路径（`UpdateType`）

| 类型 | 下载 | 安装 | 收尾 |
|---|---|---|---|
| `HTTPS` | 适配器按 `downloadUrl` 下载 ZIP 到 `packagePath`，并在下载后校验整包哈希 | `VerifyAndExtractModel` 解压（HTTPS 模型在管理器侧不再重复校验哈希，也不做 XML 检查） | 置 `READY`，清理同主版本的旧次版本目录 |
| `PLUGIN` | 适配器下载插件包；管理器在解压前按适配器给出的校验值校验整包 SHA-256，并调用 `VerifyPluginPackage` 校验签名 | `CopyModel` → 适配器安装 → XML 兼容性检查 | 置 `READY`；不兼容则由适配器删除 |
| `CLOUD_ROM` | 适配器下载整包 | **不在本服务安装**，置 `INSTALLING`，交由系统 HOTA 流程 | 等外部 `INSTALL_SUCCESS` / `INSTALL_FAILED` 回调 |

适配器回调到 `ModelStatus` 的映射见 `02` 第 4.3 节。

## 6. 状态模型

### 6.1 状态取值（`ModelStatus`）

| 取值 | 名称 | 说明 |
|---|---|---|
| 0 | `UNKNOWN` | 尚未加载状态；服务启动前内存表的默认值 |
| 1 | `READY` | 已安装，可用 |
| 2 | `UNDOWNLOADED` | 未下载 |
| 3 | `DOWNLOADING` | 下载中 |
| 4 | `DOWNLOAD_FAILED` | 下载失败 |
| 5 | `DOWNLOAD_PAUSED` | 已暂停 |
| 6 | `NEED_UPDATE` | 有新版本可用（已安装模型的更新提示） |
| 7 | `COPYING` | 插件包拷贝中 |
| 8 | `COPY_FAILED` | 拷贝失败 |
| 9 | `INSTALLING` | 安装中 |
| 10 | `INSTALL_FAILED` | 安装失败 |
| 11 | `WAITING_AUTH` | 枚举保留值。服务端从不把模型置为该状态；等待授权期间模型状态不变，业务通过回调错误码 `MANAGE_E_WAITING_AUTH` 感知 |
| 12 | `DELETING` | 清理进行中 |
| 13 | `DELETE_FAILED` | 清理失败，可重试 |
| 30 | `COMPILING` | 在线编译中 |
| 31 | `COMPILE_FAILED` | 在线编译失败 |

取值 12、13、30、31 由 `model_status_manager.cpp` 中的 `static_assert` 固定，不得改动。14 ~ 29 保留。

对外呈现：ArkTS 的 `ModelStatus` 枚举只导出 0 ~ 13；查询安装信息和模型列表时，`COMPILING` 和 `COMPILE_FAILED` 统一呈现为 `INSTALLING`（`ToBusinessModelStatus`）。只有状态回调在编译失败时携带 `INSTALL_FAILED` + `MANAGE_E_MODEL_COMPILE_FAILED`，让业务能区分编译失败和安装失败。

### 6.2 合法迁移表（`BuildValidTransitions`）

写入状态一律经过 `ModelStatusManager::SetModelStatus`：先查下表，不允许的迁移返回 `MANAGE_E_MODEL_SET_STATUS_FAILED` 并保持原状态；写入 preference 成功后才更新内存表。

| 源状态 | 允许的目标状态 |
|---|---|
| `UNKNOWN` | `READY`、`UNDOWNLOADED`、`DOWNLOAD_FAILED`、`DOWNLOAD_PAUSED`、`INSTALL_FAILED`、`COPY_FAILED`、`COMPILE_FAILED`、`NEED_UPDATE`、`DELETE_FAILED` |
| `NEED_UPDATE` | `READY`、`UNDOWNLOADED`、`DOWNLOADING`、`DELETING` |
| `DOWNLOADING` | `READY`、`DOWNLOAD_FAILED`、`DOWNLOAD_PAUSED`、`INSTALLING`、`UNDOWNLOADED`、`COPYING` |
| `READY` | `NEED_UPDATE`、`DOWNLOADING`、`UNDOWNLOADED`、`INSTALL_FAILED`、`DELETING` |
| `COMPILING` | `READY`、`INSTALL_FAILED`、`UNDOWNLOADED` |
| `COMPILE_FAILED` | `COMPILING`、`DOWNLOADING`、`READY`、`DOWNLOAD_FAILED`、`DOWNLOAD_PAUSED`、`UNDOWNLOADED`、`DELETING` |
| `DOWNLOAD_PAUSED` | `DOWNLOADING`、`UNDOWNLOADED`、`DOWNLOAD_FAILED`、`READY` |
| `DOWNLOAD_FAILED` | `DOWNLOADING`、`UNDOWNLOADED`、`DOWNLOAD_PAUSED`、`READY` |
| `UNDOWNLOADED` | `DOWNLOADING`、`UNDOWNLOADED` |
| `COPYING` | `COPY_FAILED`、`INSTALLING` |
| `COPY_FAILED` | `COPYING`、`UNDOWNLOADED`、`READY`、`DELETING` |
| `INSTALLING` | `READY`、`INSTALL_FAILED`、`DOWNLOAD_FAILED`、`COMPILING` |
| `INSTALL_FAILED` | `INSTALLING`、`UNDOWNLOADED`、`READY`、`DOWNLOAD_FAILED`、`DELETING` |
| `DELETING` | `DELETE_FAILED`、`UNDOWNLOADED` |
| `DELETE_FAILED` | `DELETING`、`UNDOWNLOADED`、`DOWNLOADING` |

说明：

- 表中没有以 `WAITING_AUTH` 为源状态的行。服务端不会把模型置为 `WAITING_AUTH`，等待授权的请求只记录在 `ModelAuthManager::pendingRequests_` 中；用户同意后授权管理器把状态写回原值，再开始下载。
- 没有以 `UNKNOWN` 为目标状态的迁移。`UNKNOWN` 只在服务启动、内存表为空时作为源状态出现。
- `DOWNLOAD_PAUSED` / `DOWNLOAD_FAILED` → `READY` 只由「取消下载但保留已安装版本」使用。
- `COPY_FAILED` / `INSTALL_FAILED` / `COMPILE_FAILED` / `NEED_UPDATE` / `READY` → `DELETING` 是 `CleanModel` 的入口。

### 6.3 服务启动时的状态收敛

`ModelStatusManager::InitModelStatus` 对每个受支持的模型读取持久化状态，并按下面的规则收敛（此时内存表为空，所以走 `UNKNOWN → …` 这一行）：

| 持久化状态 | 启动后 | 原因 |
|---|---|---|
| 无记录或 `UNKNOWN` | ROM 预装模型 → `READY`；其余 → `UNDOWNLOADED` | 初次启动 |
| `DOWNLOADING` | `DOWNLOAD_FAILED` | 下载因服务重启而中断，可由 SDK 或业务重新发起 |
| `COPYING` | `COPY_FAILED` | 拷贝中断 |
| `INSTALLING` | `INSTALL_FAILED` | 安装中断 |
| `COMPILING` | 先置 `COMPILE_FAILED`，并记入 `convergedCompileModels_`；随后 `Init` 中的 `SubmitRetriggerCompile` 对能解析出编译配置的模型立即改回 `COMPILING` 并异步重编译 | 编译中断。重编译仍失败时按 `INSTALL_FAILED` + `MANAGE_E_MODEL_COMPILE_FAILED` 通知已注册回调的业务，未注册的在注册时补发 |
| `DELETING` | `DELETE_FAILED` | 清理过程中服务退出，可再次 `CleanModel` |
| 其余状态 | 原样恢复 | — |

状态持久化在偏好文件 `dcasModelStatus`（`/data/service/el1/public/dcas_service/preference_xml/`），键名就是模型名，值是状态枚举的整数。写入后立即 `FlushSync`。

### 6.4 适配器回调状态（`ModelUpgradeStatus`）

`INIT`、`DOWNLOAD_START`、`DOWNLOADING`、`DOWNLOAD_PAUSE`、`DOWNLOAD_CANCEL`、`DOWNLOAD_FAIL`、
`DOWNLOAD_SUCCESS`、`PACKAGE_TRANSING`、`PACKAGE_TRANS_FAIL`、`PACKAGE_TRANS_SUCCESS`、
`INSTALLING`、`INSTALL_FAILED`、`INSTALL_SUCCESS`、`NO_UPDATE`。

## 7. 配置模型

```
ModelConfigManager（门面）
  ├─ CloudConfigManager    编译宏 MMS_USE_CLOUD_CONFIG；从云端清单生成并刷新本地清单
  └─ LocalConfigManager    本地清单 install_models.json 的读写、备份、安装信息落盘
```

- 构建开关：部件 feature `model_manager_service_enable_cloud_config`（默认开启）→ `use_cloud_config`（`model_manager_service.gni`）。开启时额外编译 `cloud_config_manager.cpp`、定义 `MMS_USE_CLOUD_CONFIG`、链接 curl、预装 `mms_cloud_server.json`。
- 运行时开关：ROM 只读描述文件 `/system/etc/cloud_config/mms_cloud_server.json` 是否存在，决定选择哪个后端。
- 云端清单刷新：`CheckUpdate` 入口在 `MMS_USE_CLOUD_CONFIG` 下调用 `RefreshForCheckUpdate`；刷新有最小间隔，未到时间或刷新失败时沿用当前本地清单。
- `ModelConfig` 是跨适配器边界的**纯数据契约**（`interfaces/adapter/model_download_types.h`），其中
  `downloadPath`、`downloadUrl`、`versionUrl`、`packagePath`、`installedVersion`、`downloadChecksum`
  为运行期字段，不参与序列化。

## 8. 鉴权模型（`ModelAuthManager`）

需要用户授权的场景只有一个：模型配置允许蜂窝网络（`NetworkType::NETWORK_WIFI_AND_CELLULAR`），并且当前用户还没有授权过。

### 8.1 两条授权路径

| 路径 | 发起方 | 流程 |
|---|---|---|
| 服务内置弹窗 | 业务调用 `Download` | `CheckDownloadAuth` → `RequestAuthViaDialog`：定位调用方窗口、拉起弹窗应用、登记待授权请求。`Download` 接口返回 `E_OK`，并通过回调通知业务 `MANAGE_E_WAITING_AUTH`。用户选择后弹窗通过 `IAuthResultCallback::NotifyAuthResult` 回传，`HandleAuthResult` 处理 |
| 业务自行弹窗 | 业务自己的界面 | 业务拿到用户选择后调用 IPC `DownloadByAuth(info, authResult)`。服务不弹窗，直接按结果处理 |

### 8.2 `DownloadByAuth` 的三种结果

`authResult` 不在 `DownloadAuthResult` 取值范围内时，IPC 入口直接返回 `E_INVALID_PARAM`。

| 结果 | 处理 |
|---|---|
| `DENIED(0)` | 删除当前用户对该模型的授权记录；回调业务 `MANAGE_E_USER_DENIED`；返回 `E_OK` |
| `AUTHORIZED(1)` | 模型不在支持列表 → `E_MODEL_NOT_SUPPORT`；没有有效用户 → `E_INVALID_PARAM`；模型已在下载 → 只更新在途任务的网络策略，返回 `E_OK`。否则先在内存中记录同意（记录失败 → `E_INVALID_PARAM`），再以「Wi-Fi 和蜂窝都允许」发起下载；状态、版本、磁盘检查与 `Download` 相同，失败码同步返回 |
| `AUTHORIZED_WLAN(2)` | 不记录同意，直接以「仅 Wi-Fi、但忽略 WLAN 自动下载开关」发起下载 |

**授权结果的存储**：

| 来源 | 存储 | 服务重启后 |
|---|---|---|
| 业务调用 `DownloadByAuth(AUTHORIZED)` | 仅内存缓存 `authCache_` | 丢失，业务下次需要重新询问用户 |
| 内置弹窗中用户同意 | 内存缓存 + 授权文件 `/data/service/el1/public/dcas_service/auth/<userId>/<模型名>.auth`（权限 0700）。写文件失败不影响本次下载，也不报告为拒绝 | 授权文件存在则仍然有效 |

`IsAuthorized` 先查内存缓存，再查授权文件是否存在并回填缓存。下载完成（`READY`）、取消成功、取消失败安装时，都会删除该模型在所有用户下的授权文件。

### 8.3 内置弹窗的细节

- 待授权请求按「模型名/用户 ID」作为键，同一个键已有弹窗时再次请求返回 `MANAGE_E_WAITING_AUTH`。
- 拉起弹窗前要求调用方是 HAP 应用（否则返回 `E_INVALID_PARAM`）、当前拥有焦点的主窗口属于调用方进程；找不到窗口返回 `MANAGE_E_NO_WINDOW`，窗口不是焦点返回 `MANAGE_E_WINDOW_NOT_FOCUS`。
- 弹窗拉起成功后，业务先收到一次错误码为 `E_OK`、状态为 `UNKNOWN` 的回调，随后收到 `MANAGE_E_WAITING_AUTH`。
- 弹窗异常断开时（`OnAbilityDisconnectDone`），延迟 1 毫秒后清理请求，恢复授权前的状态，并按用户拒绝通知业务。
- 结果回调与断开清理互斥：先到的一方清理请求，后到的直接返回。
- 只有 `IsMmsDialogHap()` 为真（调用方是 HAP 且 bundleName 等于 `common.h` 中常量 `MMS_AUTH_DIALOG_BUNDLE` 的取值）时，`NotifyAuthResult` 才被接受；结果只接受 `AUTHORIZED` 和 `DENIED`，传入 `AUTHORIZED_WLAN` 返回 `E_INVALID_PARAM`。
- 请求键中的用户 ID 取自调用方 token 的 `userID`，不是当前活动用户。

辅助入口 `DownloadByCaller(info, callerPid, callerTokenId)`：由另一个系统服务代应用发起下载，用于把授权弹窗定位到发起方窗口。服务端只校验调用方权限，不核对传入的 `callerPid` / `callerTokenId`。

## 9. 清理、老化与遥测

### 9.1 主动清理 `CleanModel`

| 步骤 | 处理 | 失败时返回 |
|---|---|---|
| 1. 校验 | 模型名为空或超过 256 字节 → 拒绝；模型不在配置中或为 ROM 预装 → 拒绝 | `E_INVALID_PARAM`、`MANAGE_E_MODEL_TYPE_NOT_FOUND` |
| 2. 状态判定 | 不可清理的状态：`UNKNOWN`、`UNDOWNLOADED`、`DOWNLOADING`、`DOWNLOAD_FAILED`、`DOWNLOAD_PAUSED`、`COPYING`、`INSTALLING`、`WAITING_AUTH`、`COMPILING`；其余状态允许（!80：由「可清理状态白名单」改为「不可清理状态黑名单」，master 上的白名单包含 `DELETING`） | `E_INVALID_STATE` |
| 3. 解析安装目录 | HTTPS 模型用 `v<主>_<次>_<补丁>` 子目录，非 HTTPS 模型用 `GetInstallModelDir` | `MANAGE_E_MODEL_TYPE_NOT_FOUND` |
| 4. 目录加锁 | 对安装目录内的 `.lock` 文件加独占锁（`LOCK_EX`，非阻塞）；目录不存在时跳过 | `E_MODEL_IN_USE`（锁被占用）、`E_FAULT` |
| 5. 删除文件 | 状态置 `DELETING`（失败只返回 `E_FAULT`，不改状态）；统计目录大小后递归删除；记录删除遥测；PLUGIN 模型额外删除整个模型根目录 `models/<模型名>/` | `E_FAULT`，状态置 `DELETE_FAILED`（删除目录失败时） |
| 6. 删除安装记录 | 从 `model_ota_config.json` 中移除条目 | `E_FAULT`，状态置 `DELETE_FAILED` |
| 7. 清理缓存 | 删除安装大小记录和 `mms_install_version_<模型名>` | 只打告警 |
| 8. 收敛状态 | 置 `UNDOWNLOADED` | `E_FAULT`，状态置 `DELETE_FAILED` |

持锁范围（!80）：第 1 ~ 4 步在一个短的 `mutex_` 临界区内完成；第 5 ~ 8 步（磁盘 I/O）不持有 `mutex_`，并发安全由目录独占锁和 `DELETING` 状态门禁保证。master 上整个流程持有 `mutex_`。

`DELETING` 状态对其余操作的影响：!80 在 `CheckModelInfoAndState` 中把 `DELETING` 与 `INSTALLING` / `COPYING` / `COMPILING` 同样视为「不允许操作」；master 上没有这一条。`HasActiveDeployment` 把 `DELETING` 视为活跃状态，清理期间 SA 不会空闲卸载。

### 9.2 模型目录锁协议

`interfaces/innerkits/model_dir_lock_protocol.h` 定义了 `.lock` 文件名和权限（0644），这是本仓与运行时扩展之间的约定：

- 清理方（老化扫描、`CleanModel`）在模型安装目录内对 `.lock` 加独占锁。
- 约定运行时扩展在模型加载或运行期间持有同一文件的共享锁，卸载时释放。
- `.lock` 文件在安装落盘、编译收尾和服务启动时创建（`O_CREAT | O_EXCL`，已存在视为成功）。

仓内只有 `ModelLockGuard::TryLock`（独占）被业务代码调用；`TryLockShared` 只有定义和单测。因此「正在运行的模型不能被删除」这一保证依赖运行时扩展遵守约定。

### 9.3 老化扫描（`ModelAgingManager`）

| 项 | 规则 |
|---|---|
| 触发 | 只在 SA 停止（`OnStop`）时执行一次；没有周期定时器 |
| 重入保护 | 已在扫描时跳过 |
| 总开关 | 设置项 `auto_clear_model_switch`；读取失败按关闭处理 |
| 频率 | 距上次扫描不足 24 小时则跳过；时钟回拨时跳过 |
| 候选模型 | `isSystemBasic` 的模型不老化；`agingDays` 为 0 且配置正确时不老化；`agingDays` 配置错误时按 90 天处理 |
| 过期判定 | 没有使用记录的模型不删除；距最近使用时间超过 `agingDays` 天才删除 |
| 删除 | 安装目录不存在则跳过；目录独占锁拿不到则跳过，下次再试；安装路径以 `/<模型名>` 结尾时删除整个模型根目录，否则只删版本目录；删除后清除安装记录、状态和安装大小 |
| 记录时间 | 扫描结束后记录时间，保存在偏好文件 `mmsModelLastUsed` 的 `__META_LAST_AGING_SCAN_TS__` |

### 9.4 遥测

| 模块 | 触发 | 行为 |
|---|---|---|
| `ModelTelemetryManager::ReportModelUsage` | 应用调用 IPC `ReportModelUsage` | 更新最近使用时间（偏好文件 `mmsModelLastUsed`，最多重试 3 次） |
| `RecordDownload` / `RecordDelete` | 下载到达 `READY` / 模型被删除 | 写入缓存（偏好文件 `mmsModelTelemetry`），按「模型名 + 版本」累计下载、删除次数 |
| `FlushAndClear` | 距上次上报满 24 小时，以及 SA 停止时 | 经 `HiSysEvent::Write` 上报事件 `MODEL_MANAGER_UE / MODEL_OPERATION`；全部成功才更新时间戳 |
| `ModelInstallSizeStore` | 下载到达 `READY` 时记录；服务启动时异步回填 | 保存安装目录大小（偏好文件 `dcasModelInstallSize`），供 `GetModelList` 和磁盘预检使用；模型删除时清除 |

## 10. 轻量系统形态（`lite_adapter/`）

与标准系统共用同一份 `framework/`、`utils/` 业务源码，仅在平台能力和进程/IPC 形态上隔离：

| 维度 | 标准系统 | 轻量系统 |
|---|---|---|
| 服务注册 | `SystemAbility` + SA profile | `samgr_lite` |
| IPC | Binder，IDL 生成 | `ipc_single`，`lite_adapter/ipc/mms_codec.h` 手工编解码 |
| 服务端入口 | `services/` | `lite_adapter/service/` |
| 客户端 | `client/` | `lite_adapter/client/` |
| 平台库 | ffrt、Preferences、libxml2、OpenSSL… | `compat/include`（同名头垫片）+ `port/`（替换实现） |
| 更新通道 | HTTPS / PLUGIN / CLOUD_ROM | **仅 HTTPS**，其余返回 `E_MODEL_NOT_SUPPORT` |
| 鉴权弹窗 | 支持 | 不支持；`ModelAuthManager` 的轻量实现中 `RequestAuthViaDialog` 直接返回 `E_OK`，`IsAuthorized` 恒为真 |
| 多用户 | 支持 | 不支持，`userId` 恒为 0 |

构建守卫统一写成 `if (defined(ohos_lite)) { … } else { … }`，轻量系统适配不得改动业务源码。

本次变化：`lite_adapter/port/mms_auth_lite.cpp` 补充实现了 `GrantAuthorization`（`userId >= 0` 即返回 true），与标准系统的接口保持一致。

当前状态（上一版在提交 `c8e5090` 上的结论，本次没有重新验证）：该目录的客户端和服务端与业务头文件、核心源不一致，无法编译。客户端的请求缓冲为 16 KB，超过了 `ipc_single` 规定的 8 KB 上限，初始化函数不生效，之后会向未初始化的结构体写入。分发函数没有标准系统入口处的权限校验和初始化检查，服务端的应答也没有被客户端解析。使用前需要先解决这些问题。

与标准系统相比的几点差异：

| 项 | 标准系统 | 轻量适配层 |
|---|---|---|
| 调用者校验 | 权限、token 类型和系统应用判定 | 没有自身校验，只受 `samgr_lite` 的 uid 策略约束 |
| 初始化检查 | 每个入口先检查 | 没有 |
| 客户端回调管理 | 按进程隔离，客户端退出后自动清理 | 按模型名保存客户端标识，没有退出清理 |
| 定时器实现 | FFRT 队列 | 每个任务一个独立线程 |
| 偏好文件 | 系统的 Preferences 组件 | 行式文本文件，每次写入整文件重写 |

轻量侧的 IPC 消息码定义在 `lite_adapter/ipc/mms_ipc_code.h`，服务名为 `dcas_model_manager`，命令字从 1 开始依次为：检查更新、注册状态回调、注销状态回调、查询安装信息、下载、暂停、恢复、取消，以及服务端到客户端的状态推送（命令字 9）。请求数据用 `ipc_single` 的 `IpcIo` 手工编排，`ModelDownloadInfo` 的字段顺序为：状态（int32）、模型名、路径、版本号（三个字符串）、是否启用（bool）、进度（uint8）、模型大小（uint64）、扩展参数（字符串），读写两侧顺序一致。

## 11. 关键文件索引

| 文件 | 职责 |
|---|---|
| `services/interface/IModelManagerService.idl` | IPC 接口定义（17 个方法；改接口必须同步客户端与测试） |
| `services/src/model_manager_service.cpp` | SA 生命周期、权限校验、IPC 入口 |
| `services/src/service_callback_manager.cpp` | 按调用方 PID 管理状态回调，客户端死亡时清理 |
| `services/src/auth_result_callback.cpp` | 弹窗回传授权结果的回调对象 |
| `client/src/mms_client.cpp` | 客户端接口、周期更新检查 |
| `client/src/mms_manager.cpp` | 按需拉起服务、代理获取、服务死亡后的自动恢复 |
| `client/src/mms_model_status_callback.cpp` | 客户端侧状态回调，维护自动恢复标志 |
| `client/src/model_status_dispatcher.cpp` | 客户端侧状态回调分发 |
| `framework/native/model_manager/src/model_file_manager.cpp` | 请求编排、安装落盘、在线编译、启动恢复、清理、通知 |
| `framework/native/model_manager/src/model_download_manager.cpp` | 下载调度、槽位、网络门控、适配器回调分派 |
| `framework/native/model_manager/src/model_status_manager.cpp` | 状态持久化与合法迁移 |
| `framework/native/model_manager/src/model_config_manager.cpp` | 清单门面、安装路径解析 |
| `framework/native/model_manager/src/cloud_config_manager.cpp` | 云端清单拉取、解析、合并、刷新节流 |
| `framework/native/model_manager/src/local_config_manager.cpp` | 本地清单读写、备份、安装信息 |
| `framework/native/model_auth_manager/src/model_auth_manager.cpp` | 授权弹窗、授权文件、授权缓存 |
| `framework/native/model_auth_manager/src/dialog_connection.cpp` | 弹窗连接与断开回调 |
| `framework/native/model_aging_manager/src/model_aging_manager.cpp` | 老化扫描 |
| `framework/native/model_aging_manager/src/model_lock_guard.cpp` | 模型目录的 `.lock` 文件锁 |
| `framework/native/model_telemetry_manager/src/model_telemetry_manager.cpp` | 遥测采集与上报 |
| `framework/native/model_telemetry_manager/src/model_install_size_store.cpp` | 安装目录大小缓存 |
| `framework/native/model_telemetry_manager/src/last_used_time_store.cpp` | 最近使用时间 |
| `framework/common/src/network_manager.cpp`、`mms_event_subscriber.cpp` | 网络状态与公共事件 |
| `framework/native/model_utils/src/model_version_utils.cpp` | 版本解析与比较 |
| `framework/native/model_utils/src/model_xml_parser.cpp` | PLUGIN 模型 XML 解析 |
| `interfaces/innerkits/model_download_info.h` | `ModelDownloadInfo`、`ModelStatus`、`DownloadAuthResult` |
| `interfaces/innerkits/model_dir_lock_protocol.h` | 模型目录锁协议常量 |
| `interfaces/innerkits/mms_client.h` | 原生客户端接口 |
| `interfaces/adapter/i_model_download_adapter.h`、`i_model_runtime_adapter.h`、`model_download_types.h` | 适配器 ABI 契约 |
| `common/include/common.h`、`mms_error_code.h` | 路径、权限常量；错误码 |
| `utils/src/file_utils.cpp` | 路径规范化、目录与文件操作、权限设置、磁盘空间 |
| `utils/src/mms_zip_extractor.cpp` | ZIP 解压 |
| `utils/src/mms_ffrt.cpp` | `MMSTimer` 具名定时器、SA 延迟卸载与保活 |
| `utils/src/mms_scheduled_timer.cpp`、`mms_timer_info.cpp` | `MmsScheduledTimer`（客户端） |
| `utils/src/mms_extend_loader.cpp` | 两个扩展 SO 的加载与卸载 |
| `utils/include/mms_logger.h` | 日志宏与检查宏 |
| `sdk/napi/src/modelmanager_napi.cpp`、`modelmanager_napi_status.cpp`、`modelmanager_public_error.cpp` | NAPI 接口、回调注册表、错误码映射 |
| `sdk/ets/modelManager/idl/ohos.data.modelManager.taihe`、`src/ohos.data.modelManager.impl.cpp` | ArkTS 接口定义与 ANI 实现 |
| `etc/sa_profile/dcas_service.json`、`etc/init/dcas_service.cfg` | SA 注册与进程配置 |
| `etc/hisysevent/mms_model_telemetry.yaml` | 遥测事件定义 |
| `lite_adapter/` | 轻量系统适配层 |

### 11.1 改动前需要格外小心的路径

| 路径 | 风险 | 改动前要读 |
|---|---|---|
| `interfaces/adapter/` | ABI 契约。接口、结构体布局、枚举取值与仓库之外的适配器和运行时扩展绑定 | `02` 第 4 节，`03` 第 12 节 |
| `interfaces/innerkits/model_download_info.h`、`services/interface/IModelManagerService.idl` | 序列化顺序和接口顺序是客户端与服务端之间的兼容性契约，只能追加 | `02` 第 2、3 节 |
| `interfaces/innerkits/model_dir_lock_protocol.h` | 与运行时扩展共享的锁文件约定 | `01` 第 9.2 节 |
| `common/include/mms_error_code.h` | 错误码取值已经发布，只能追加 | `02` 第 8 节 |
| `framework/native/model_manager/src/model_download_manager.cpp` | 并发最集中的文件：两把锁、槽位、队列、适配器回调都在这里 | `01` 第 5 节，`03` 第 2 节 |
| `framework/native/model_manager/src/model_file_manager.cpp` | 请求编排、状态迁移、清理；`mutex_` 为递归锁，多个入口整体持有 | `01` 第 4、6、9 节 |
| `framework/native/model_manager/src/model_status_manager.cpp` | 迁移表决定哪些状态变化被接受 | `01` 第 6.2 节 |
| `services/src/model_manager_service.cpp` | 所有 IPC 入口的权限校验 | `02` 第 2.2 节，`03` 第 5 节 |
| `utils/src/file_utils.cpp` | `DeleteDir` 是递归删除，本身没有目录白名单，由调用方保证目标范围 | `03` 第 4.3 节 |
| `framework/native/model_manager/src/cloud_config_manager.cpp` | 处理云端响应，并把结果写入决定「哪些模型会被删除」的清单 | `03` 第 4、6 节 |
| `lite_adapter/` | 无法编译，改动后没有构建检查兜底 | `01` 第 10 节，`03` 第 11 节 |

知识库中没有更细粒度的指导文件。

## 12. SA 生命周期

### 12.1 启动（`Init` → `OnStart`）

| 序 | 动作 | 失败处理 |
|---|---|---|
| 1 | 订阅公共事件 | — |
| 2 | 加载下载适配器 SO | 只打告警，服务照常启动 |
| 3 | `ModelFileManager::Init`：打开偏好文件；加载清单；初始化遥测和安装大小缓存；删除残留模型目录；清理残留 OTA 记录；补建 `.lock` 文件；收敛各模型状态；注册下载回调和授权检查函数；异步重触发编译；初始化最近使用时间 | 偏好文件、清单、状态、最近使用时间初始化失败时 `Init` 失败 |
| 4 | 置已初始化标志 | — |
| 5 | `OnStart`：设置保活检查；`Publish`。`Init` 失败时 `OnStart` 不中止：SA 照常 `Publish`，所有 IPC 入口返回 `E_NOT_INIT`，空闲后卸载 | `Publish` 失败时安排空闲卸载并返回 |

master 上第 3 步末尾还会提交一个异步任务，检测全部 PLUGIN 模型是否有更新并同步 `NEED_UPDATE` / `READY` 状态；!80 移除了这个任务，更新状态只由业务调用 `CheckUpdate` 或 SDK 的周期检查刷新。

### 12.2 停止（`OnStop`）

有活跃部署时打告警 → 取消订阅 → 销毁全部运行时实例 → 老化扫描 → 遥测上报 → `ModelFileManager::Deinit` → 取消全部定时器 → 卸载扩展。

## 13. 相关仓库

| 仓库 | 关系 |
|---|---|
| `openharmony-sig/distributeddatamgr_model_download_adapter` | 下载适配器实现，独立部件，产出 `libmms_download_adapter.z.so` |
| `openharmony-models/MMS_Model_Repository` | 云端模型仓，维护清单与模型包 |
| `openharmony/docs` | ArkTS 接口文档（apis-model-manager-system-kit） |
