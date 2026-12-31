# 02 Interfaces and Data Specifications

> 依据：`openharmony/distributeddatamgr_model_manager_service` master `ca07a1c` 叠加 PR !80（`e3a2809`）；标注「!80」的内容只在 PR !80 中成立。
> 接口定义以 `services/interface/IModelManagerService.idl`、`interfaces/innerkits/*.h`、
> `interfaces/adapter/*.h`、`sdk/ets/modelManager/idl/ohos.data.modelManager.taihe` 为准。

## 1. 调用链与三层接口面

```
ArkTS 系统接口   @ohos.data.modelManager                 sdk/ets/.../ohos.data.modelManager.taihe（ANI）
                                                          sdk/napi（NAPI，供旧版 ArkTS 运行时使用）
原生客户端接口   MMSClient（单例）                         interfaces/innerkits/mms_client.h
进程间接口       OHOS.ModelManagerService.IModelManagerService   services/interface/IModelManagerService.idl
扩展接口         IModelDownloadAdapter / IModelRuntimeExtend     interfaces/adapter/
```

上层接口是下层接口的薄封装：**ArkTS → NAPI/ANI → MMSClient → IPC → ModelManagerService → ModelFileManager**。
新增能力必须沿这条链路逐层补齐：IDL → 服务入口 → `ModelFileManager` → `MMSClient` → NAPI → ANI（taihe IDL 与 impl）→ 错误码映射 → 测试；并同步 `lite_adapter/`（若轻量系统也需要）。

## 2. IPC 接口（`IModelManagerService`）

### 2.1 接口清单（按 IDL 声明顺序）

| # | 方法 | 入参 | 出参 | 权限校验 | 同步返回的含义 |
|---|---|---|---|---|---|
| 1 | `CheckUpdate` | `ModelDownloadInfo`（只需 `name`） | `modelInfo` 回填、`bool isUpdateAvailable` | 下载类 | 是否有同主版本内的新版本 |
| 2 | `RegisterStatusCallback` | `ModelDownloadInfo`、`IModelStatusCallback` | — | 下载类 | 已登记回调 |
| 3 | `UnregisterStatusCallback` | `ModelDownloadInfo` | — | 下载类 | 已移除当前进程在该模型下的回调 |
| 4 | `GetInstallInfo` | `String modelName` | `ModelDownloadInfo` | 下载类 | 已安装模型的信息 |
| 5 | `GetModelList` | — | `List<ModelDownloadInfo>` | 授权类（!80：master 上为下载类） | 恒为 `E_OK` |
| 6 | `CleanModel` | `ModelDownloadInfo` | — | 清理类 | 删除是否完成 |
| 7 | `Download` | `ModelDownloadInfo` | — | 下载类 | 已入队或等待授权；传输结果经回调通知 |
| 8 | `DownloadByCaller` | `ModelDownloadInfo`、`int pid`、`unsigned int tokenId` | — | 授权类 | 同上 |
| 9 | `Cancel` | `ModelDownloadInfo` | — | 下载类 | 见 2.4 |
| 10 | `Pause` | `ModelDownloadInfo` | — | 下载类 | 见 2.4 |
| 11 | `Resume` | `ModelDownloadInfo` | — | 下载类 | 见 2.4 |
| 12 | `DownloadByAuth` | `ModelDownloadInfo`、`int authResult` | — | 授权类 | 见 2.5 |
| 13 | `ReportModelUsage` | `String modelName` | — | 下载类 | 使用记录已保存 |
| 14 | `LoadModel` | `String modelName`、`MmsModelRuntimeConfig` | — | 运行时类 | 模型已加载 |
| 15 | `RunModel`（内存版） | `String modelName`、`List<List<unsigned char>> input` | `List<List<float>> output` | 运行时类 | 推理完成 |
| 16 | `RunModel`（fd 版） | `String modelName`、`inputFd`、`inputSize`、`outputFd`、`outputSize` | — | 运行时类 | 推理完成 |
| 17 | `UnloadModel` | `String modelName` | — | 运行时类 | 模型已卸载 |

回调接口：

| 接口 | 方法 | 说明 |
|---|---|---|
| `IModelStatusCallback` | `void OnModelStatusChanged(int error, ModelDownloadInfo info)` | 服务端向业务推送状态；`error` 为 0 或 `MMSError` |
| `IAuthResultCallback` | `void NotifyAuthResult(String modelName, int authResult)` | 授权弹窗回传结果；只接受 `AUTHORIZED`、`DENIED`，且调用方必须是弹窗应用 |

接口号由 IDL 按声明顺序分配。**新增接口只能追加在末尾**，否则客户端和服务端的接口号会错位。

### 2.2 权限矩阵

权限常量（`common/include/common.h`）：

| 常量 | 权限名 |
|---|---|
| `PERMISSION_MMS_AUTH_MODEL` | `ohos.permission.AUTH_MODEL_DOWNLOAD` |
| `PERMISSION_MMS_OTA` | `ohos.permission.DCAS_OTA_PERMISSION`（历史权限） |
| `PERMISSION_MMS_RUNTIME` | `ohos.permission.DCAS_RUN_MODEL` |
| `PERMISSION_MMS_DELETE_MODEL_FILE` | `ohos.permission.DELETE_MODEL_FILE` |

服务端校验函数（`services/src/model_manager_service.cpp`）：

| 函数 | 权限要求 | 调用方类型要求 | 使用它的接口 |
|---|---|---|---|
| `VerifyDownloadPermission` | 持有 `AUTH_MODEL_DOWNLOAD`；否则必须持有 `DCAS_OTA_PERMISSION` | 后一种情况下还必须是 native 进程（`TOKEN_NATIVE`）或系统应用（`TOKEN_HAP` 且 `IsSystemAppByFullTokenID` 为真） | `CheckUpdate`、`RegisterStatusCallback`、`UnregisterStatusCallback`、`GetInstallInfo`、`Download`、`Cancel`、`Pause`、`Resume`、`ReportModelUsage`；master 上还有 `GetModelList` |
| `VerifyAuthPermission` | 只接受 `AUTH_MODEL_DOWNLOAD` | 不检查 token 类型 | `DownloadByCaller`、`DownloadByAuth`；!80 起还有 `GetModelList` |
| `VerifyDeletePermission` | 只接受 `DELETE_MODEL_FILE` | native 进程或系统应用 | `CleanModel` |
| `VerifyRuntimePermission` | 只接受 `DCAS_RUN_MODEL` | native 进程或系统应用 | `LoadModel`、`RunModel`、`UnloadModel` |

规则：

1. 每个 IPC 入口的处理顺序：`isInitialized_`（否则 `E_NOT_INIT`）→ 权限（否则 `E_NO_PERMISSION`）→ 参数校验 → 业务。
2. 系统应用的判定传入的是调用方的 tokenId，不是 uid。
3. 权限校验函数只返回 `bool`；`E_NO_PERMISSION` 由调用点给出。
4. `DownloadByAuth` 和 `DownloadByCaller` **不校验调用方身份**：前者不检查是否为弹窗应用或业务应用，后者不核对传入的 `callerPid` / `callerTokenId`。

ArkTS 侧（NAPI 与 ANI 相同）的前置检查顺序：设备类型（`phone`、`pc`、`tablet`、`2in1` 之外返回 801）→ 系统应用（否则 202）→ 权限（否则 201）。除 `cleanModel` 校验 `DELETE_MODEL_FILE` 外，其余接口都校验 `AUTH_MODEL_DOWNLOAD`。

### 2.3 查询与清理类接口的行为

**`CheckUpdate(info)`** → `ModelFileManager::CheckModelNeedUpdate`

| 步骤 | 行为 |
|---|---|
| 模型是否受支持 | 不支持 → `MANAGE_E_MODEL_TYPE_NOT_FOUND` |
| 网络 | 非 HTTPS 模型先按配置的网络类型检查，不满足时返回网络错误码 |
| 检测 | `PLUGIN`、`HTTPS`、`CLOUD_ROM` 各自调用对应的检测函数；结果写入内存中的目标版本表和包大小表 |
| 状态 | 只做检测，不修改模型状态 |

**`GetInstallInfo(modelName)`** → `GetInstallModelInfo`

- 模型名为空 → `E_INVALID_PARAM`。
- 模型未安装 → `MANAGE_E_MODEL_NOT_PRE_INSTALL`（ArkTS 37002002）。
- 模型处于 `INSTALLING` / `COMPILING` / `COMPILE_FAILED` 时按「包含在途版本」的视图返回。
- 回填字段：`version`、`status`（`COMPILING` / `COMPILE_FAILED` 呈现为 `INSTALLING`）、`path`（ROM 预装取 `romPath`；HTTPS 为 `otaPath/v<主>_<次>_<补丁>/`；PLUGIN 为 `otaPath/<版本>/`；CLOUD_ROM 依赖系统参数，取不到时返回 `MANAGE_E_CLOUD_ROM_GET_VERSION_CONFIG_FAILED`）、`isEnabled`。

**`GetModelList()`** → `ModelFileManager::GetModelList`

- 只返回非 ROM 预装、`updateType == PLUGIN` 的模型；HTTPS、CLOUD_ROM、ROM 预装模型不在列表中。
- 未安装的模型合成一条：状态取该模型的当前状态（经 `ToBusinessModelStatus` 转换），`UNDOWNLOADED` 时 `modelSize` 为 0，路径为 `otaPath/<版本>/`。
- `modelSize` 只读安装大小缓存，不扫描目录。
- 恒返回 `E_OK`，先清空输出列表。

**`CleanModel(info)`** 的完整流程见 `01` 第 9.1 节。要点：

- 模型名为空或超过 256 字节 → `E_INVALID_PARAM`。
- 模型不在配置中或为 ROM 预装 → `MANAGE_E_MODEL_TYPE_NOT_FOUND`。
- 状态不允许清理 → `E_INVALID_STATE`（ArkTS 37003001）。
- 安装目录被占用 → `E_MODEL_IN_USE`（ArkTS 37003007）。
- 删除目录、移除安装记录、收敛状态失败 → `E_FAULT`，状态置为 `DELETE_FAILED`，可再次调用重试。取目录锁失败（锁被占用以外的原因）或置 `DELETING` 失败 → `E_FAULT`，状态不变。
- 成功后状态为 `UNDOWNLOADED`，不向业务回调。

### 2.4 下载控制类接口的行为

公共前置（`CheckModelInfoAndState`）：模型不受支持 → `E_MODEL_NOT_SUPPORT`；状态为 `UNKNOWN`、`INSTALLING`、`COPYING`、`COMPILING`（!80 还有 `DELETING`）→ `MANAGE_E_MODEL_INVALID_STATUS`。

| 接口 | 允许的状态 | 行为 | 不允许时返回 |
|---|---|---|---|
| `Download(info)` | `UNDOWNLOADED`、`READY`、`NEED_UPDATE`、`COMPILE_FAILED`、`DELETE_FAILED` 发起新下载；`DOWNLOAD_FAILED`、`DOWNLOAD_PAUSED`、`COPY_FAILED`、`INSTALL_FAILED` 转为续传；`WAITING_AUTH` 也走续传分支，但会被下载管理器以 `E_INVALID_STATE` 拒绝（服务端不会把模型置为该状态） | 网络检查（仅非 HTTPS 模型，不满足时同步返回网络错误码）→ 版本检测 → 路径解析 → 磁盘空间预检 → 授权检查 → 入队。下载管理器中存在该模型的在途任务时直接返回 `E_OK`；状态为 `DOWNLOADING` 但没有在途任务时修复为 `DOWNLOAD_FAILED` 并按续传处理 | `E_MODEL_NOT_SUPPORT`（HTTPS 模型未启用且主版本为 0）、`MANAGE_E_MODEL_NO_NEW_VERSION`、`E_NO_DISK_SPACE`、授权相关错误码 |
| `Pause(info)` | 只有 `DOWNLOADING` | 记录为业务暂停，调用适配器暂停；之后由适配器上报暂停，服务以 `E_OK` 通知业务 | 其余状态直接返回 `E_OK`，不调用适配器 |
| `Resume(info)` | `DOWNLOAD_PAUSED`、`DOWNLOAD_FAILED`、`COPY_FAILED`、`INSTALL_FAILED` | 前两种先检查网络，不满足时直接返回网络错误码（不再静默入队）；后两种包已在磁盘，直接续装。续传保留已下载内容 | `READY`、`UNDOWNLOADED`、`DOWNLOADING` → `E_INVALID_STATE`；其余状态由下载管理器返回 `E_INVALID_STATE` |
| `Cancel(info)` | 见 `01` 第 5.5 节 | — | `MANAGE_E_MODEL_INVALID_STATUS` |

下载的同步返回值与回调的关系：

| 同步返回 | 含义 | 后续 |
|---|---|---|
| `E_OK` | 已入队开始下载、已在下载中，或需要用户授权（弹窗已拉起）。等待授权时，服务在返回前已回调业务 `MANAGE_E_WAITING_AUTH`（ArkTS 37004001），用户选择后回调 `MANAGE_USER_AGREE` 或 `MANAGE_E_USER_DENIED` | 进度和结果经回调通知 |
| 其余错误码 | 前置检查失败 | 没有后续回调 |

### 2.5 `DownloadByAuth(info, authResult)`

服务端：`authResult` 不在 `DownloadAuthResult` 取值范围内 → `E_INVALID_PARAM`；模型名为空、含 `/` 或含 `\0` → `E_INVALID_PARAM`。

| `authResult` | 处理 | 返回 | 回调 |
|---|---|---|---|
| `DENIED(0)` | 删除当前用户对该模型的授权记录（失败只告警） | `E_OK` | `MANAGE_E_USER_DENIED`（ArkTS 37004002） |
| `AUTHORIZED(1)` | 模型不受支持 → `E_MODEL_NOT_SUPPORT`；否则记录内存中的同意（记录失败 → `E_INVALID_PARAM`），以 Wi-Fi 和蜂窝都允许发起下载 | 下载前置检查的错误码，或 `E_OK` | 与 `Download` 相同 |
| `AUTHORIZED_WLAN(2)` | 不记录同意，以仅 Wi-Fi、忽略 WLAN 自动下载开关发起下载 | 同上 | 同上 |

模型正在下载时调用：不重新发起，只更新在途任务的网络策略（`ApplyNetworkPolicy`）。新策略不允许当前网络时，任务被暂停并转入 pending。

### 2.6 运行时类接口

| 接口 | 前置检查 | 行为 |
|---|---|---|
| `LoadModel` | 运行时扩展已加载；安装路径可解析（否则 `MANAGE_E_MODEL_TYPE_NOT_FOUND`） | `deviceId` 取 `devices_[0]`（为空时取 0）；调用 `LoadModelInstance` |
| `RunModel`（内存版） | 运行时扩展已加载 | 调用 `RunModelInstance` |
| `RunModel`（fd 版） | 运行时扩展已加载 | 调用 `RunModelInstanceWithFd`；**所有分支都关闭传入的两个 fd** |
| `UnloadModel` | 运行时扩展已加载 | 调用 `UnloadModelInstance` |

### 2.7 回调分发（`ServiceCallbackManager`）

| 规则 | 说明 |
|---|---|
| 存储 | 按模型名、再按调用方 PID 保存回调对象；同一模型同一 PID 重复注册时覆盖。模型名为空或回调为空 → `E_INVALID_PARAM` |
| 分发 | 管理器的状态通知经 `MMSTimer`（任务名 `ModelStatusChange`，延迟 1 毫秒）投递过来，因此回调实际运行在定时器线程上：收到 `OnModelStatusChanged` 后，在该线程上**同步**逐个调用该模型下所有 PID 的回调；没有订阅者时只打告警 |
| 客户端死亡 | 每个 PID 只登记一个死亡通知对象，挂在该 PID **第一次**注册时传入的回调对象上；客户端死亡后清除该 PID 的全部回调 |
| 注销 | `UnregisterStatusCallback` 只移除当前 PID 在该模型下的回调，不移除死亡通知对象 |

## 3. 数据结构

### 3.1 `ModelDownloadInfo`（`interfaces/innerkits/model_download_info.h`）

| 字段 | 类型 | 方向 | 约束 |
|---|---|---|---|
| `name` | `std::string` | 入 / 出 | 模型名，全链路唯一标识，非空；客户端限制不超过 256 字节 |
| `path` | `std::string` | 出 | 已安装模型路径；未安装为空 |
| `version` | `std::string` | 入 / 出 | `v<major>.<minor>.<patch>`；从未安装为 `v0.0.0` |
| `status` | `ModelStatus` | 出 | 取值 0 ~ 13 或 30、31，超出范围的值拒绝反序列化 |
| `isEnabled` | `bool` | 出 | 对应清单的 `modelEnable` |
| `progress` | `uint8_t` | 出 | 0 ~ 100 |
| `modelSize` | `uint64_t` | 出 | 模型包字节数 |
| `modelId` | `std::string` | 出 | 清单中的模型标识 |
| `extParam` | `std::string` | 入 / 出 | 预留扩展参数，最长 4096 |

序列化顺序：`status, name, path, version, isEnabled, progress, modelSize, modelId, extParam`。
**顺序与类型是客户端和服务端之间的兼容性契约，只能在末尾追加字段。** 已有的例外：`modelId` 加入时插在 `modelSize` 和 `extParam` 之间，没有放在末尾；客户端和服务端因此必须同时升级。

反序列化的容错：`status` 越界时整体失败；`modelId`、`extParam` 读取失败时清空该字段并继续成功；字符串长度在反序列化时不检查，长度上限只在 NAPI / ANI 解析层和 `CleanModel`、`ReportModelUsage` 中检查。

### 3.2 `ModelStatus` 与 `DownloadAuthResult`

`ModelStatus` 的全部取值见 `01` 第 6.1 节。

| 值 | `DownloadAuthResult` | 对应的网络类型 |
|---|---|---|
| 0 | `DENIED` | — |
| 1 | `AUTHORIZED` | `NetworkType::NETWORK_WIFI_AND_CELLULAR` |
| 2 | `AUTHORIZED_WLAN` | `NetworkType::NETWORK_ONLY_WIFI_AUTH` |

### 3.3 `MmsModelRuntimeConfig`（`interfaces/innerkits/model_runtime_types.h`）

| 字段 | 类型 | 默认值 | 取值范围 | 反序列化校验 |
|---|---|---|---|---|
| `performance_` | `MmsModelPerformanceMode` | `MEDIUM` | `NONE(0)` … `EXTREME(4)` | 校验 |
| `devices_` | `vector<MmsModelExecuteDevice>` | `{NPU}` | 元素取 `NPU(0)` / `CPU(1)` / `GPU(2)`；个数 ≤ 3 | 校验 |
| `bandMode_` | `MmsModelBandMode` | `NORMAL` | `UNSET(0)` … `HIGH(3)` | 校验 |
| `modelFile_` | `std::string` | 空 | 模型内文件名 | 不校验 |

序列化顺序：`performance`（int32）→ `devices`（uint32 个数 + N 个 int32）→ `bandMode`（int32）→ `modelFile`（string）。任一项校验失败则反序列化返回空指针。

### 3.4 `ModelConfig`（`interfaces/adapter/model_download_types.h`）

跨「服务 ↔ 下载适配器」边界的纯数据结构，是 **ABI 契约的一部分**：

| 字段组 | 字段 | 说明 |
|---|---|---|
| 标识 | `modelName`、`modelId`、`serviceName`、`usingServices` | 模型标识与使用方 |
| 版本 | `modelVersionCode`、`cloudVersion`、`supportVersions` | `supportVersions` 仅 HTTPS 模型使用，每个主版本一个最新次版本 |
| 路径 | `romPath`、`otaPath`、`downloadPath` | `otaPath` 为安装目录 |
| 运行期（不序列化） | `downloadUrl`、`versionUrl`、`packagePath`、`installedVersion`、`downloadChecksum` | 由服务在下载前解析填充 |
| 开关 | `modelEnable`、`needsCompile`、`romInstall` | — |
| 枚举 | `network`、`updateType`、`modelType`（`AdapterFrameworkType`） | `network` 取 `NETWORK_ONLY_WIFI(0)` / `NETWORK_WIFI_AND_CELLULAR(1)` / `NETWORK_ONLY_WIFI_AUTH(2)`；`updateType` 取 `PLUGIN(0)` / `CLOUD_ROM(1)` / `HTTPS(2)` |
| 老化 | `agingDays`（0 表示未配置）、`agingDaysMisconfigured`、`isSystemBasic` | 系统基础模型不老化 |

### 3.5 授权记录

| 项 | 说明 |
|---|---|
| 内存缓存键 | `ModelAuthManager` 中为 `<模型名>/<userId>` |
| 授权文件 | `/data/service/el1/public/dcas_service/auth/<userId>/<模型名>.auth`，空文件，权限 0700 |
| 删除时机 | `DownloadByAuth(DENIED)`（删除当前用户的）；下载到达 `READY`、取消成功、取消失败安装（删除所有用户的） |
| 模型名校验 | 为空、含 `/`、含 `\0` 的模型名不记录授权 |

## 4. 扩展接口

### 4.1 `IModelDownloadAdapter`（下载适配器）

| 方法 | 职责 | 服务侧如何使用返回值 |
|---|---|---|
| `CheckModelInfo(config, versions)` | 查询可用版本 | 非 0 视为检测失败 |
| `Download(config, callback)` | 启动下载，进度经 `callback` 上报 | 非 0 视为启动失败，按 `DOWNLOAD_FAILED` 结束任务 |
| `Pause(config)` | 暂停传输 | 非 0 透传给业务；服务因网络暂停时失败则直接释放槽位 |
| `Cancel(config)` | 取消传输 | 非 0 透传给业务 |
| `Delete(config)` | 删除下载产物 | 用于取消失败安装时清理模型包 |
| `Install(configs, fds)` | 安装插件包 | — |
| `GetUpdateInfo(config, info)` | 查询更新信息 | — |
| `RegisterDownloadCallback(config, callback)` | 为模型补注册回调 | 服务重启后、非 HTTPS 模型恢复操作前调用 |
| `RegisterAutoUpgrade(config)` | 插件自升级 | — |
| `VerifyPluginPackage(packagePath)` | 校验插件包签名 | 适配器负责具体的校验实现 |

ABI 约束（修改必须与适配器仓同步）：

- SO 文件名固定：`libmms_download_adapter.z.so`。
- 工厂符号固定：`CreateModelDownloadAdapter`、`DestroyModelDownloadAdapter`。
- `model_download_types.h` 中的结构体与枚举取值不可变更，只能追加。`NetworkType::NETWORK_ONLY_WIFI_AUTH = 2` 和 `ModelUpdateCallbackInfo::pauseErr` 是近期追加的内容，旧适配器不会填 `pauseErr`（保持 0）。

### 4.2 `IModelRuntimeExtend`（运行时扩展）

`LoadModelInstance`、`RunModelInstance`、`RunModelInstanceWithFd`、`UnloadModelInstance`、
`DestroyAllInstances`、`CompileModel`。SO 名 `libmms_runtime_extend.z.so`，收到运行时请求时才加载，只尝试加载一次。

| 约定 | 内容 |
|---|---|
| `CompileModel` 返回 | `E_OK` 且 `outputPath` 非空表示编译成功；`E_OK` 且 `outputPath` 为空表示环境不支持编译；其余返回值表示失败 |
| 目录共享锁 | 模型加载或运行期间，扩展必须在 `<modelPath>/.lock` 上持有共享锁（`LOCK_SH`），卸载时释放；清理方对同一文件加独占锁。锁文件名 `.lock`、权限 0644 定义在 `interfaces/innerkits/model_dir_lock_protocol.h` |

### 4.3 `ModelUpgradeStatus` 到 `ModelStatus` 的映射

适配器回调统一进入 `ModelDownloadManager::DownloadCallback`，按 `status` 分派：

| `ModelUpgradeStatus` | 写入的 `ModelStatus` | 通知业务的错误码 | 是否释放槽位 |
|---|---|---|---|
| `DOWNLOADING` | `DOWNLOADING` | 透传 | 否 |
| `PACKAGE_TRANSING` | `COPYING` | 透传 | 否 |
| `DOWNLOAD_SUCCESS` | `CLOUD_ROM` 置 `INSTALLING`，其余保持不变 | `E_OK` | 否；随后进入拷贝或安装 |
| `PACKAGE_TRANS_SUCCESS` | `INSTALLING` | `E_OK` | 否 |
| `INSTALLING` | `INSTALLING` | 透传 | 否 |
| `INSTALL_SUCCESS` | `READY` | 透传 | 是 |
| `INSTALL_FAILED` | `INSTALL_FAILED` | 透传适配器给出的错误码；服务端自行安装失败（`InstallModel`）时为 `E_NO_DISK_SPACE`（空间不足）或 `MANAGE_E_MODEL_INSTALL_FAILED` | 是 |
| `DOWNLOAD_FAIL` | `DOWNLOAD_FAILED` | `MANAGE_E_MODEL_DOWNLOAD_FAILED` | 是 |
| `PACKAGE_TRANS_FAIL` | `COPY_FAILED` | `MANAGE_E_MODEL_COPY_FAILED` | 是 |
| `DOWNLOAD_PAUSE` | `DOWNLOAD_PAUSED` | 见 `01` 第 5.4 节的只回调一次规则 | 服务已通知过时释放 |
| `DOWNLOAD_CANCEL`、`INIT` | 恢复为取消前的状态：已安装为 `READY`，否则 `UNDOWNLOADED` | 状态有变化时为 `E_OK` | 是 |
| `NO_UPDATE` | 不改 | 不通知 | 是 |
| 其余取值 | `DOWNLOADING` | `MANAGE_E_MODEL_DOWNLOAD_FAILED` | 是 |

模型已不在槽位和队列中时：只有 `DOWNLOAD_CANCEL` 继续处理，其余回调直接忽略。

### 4.4 适配器回调对象（`ModelUpdateCallbackInfo`）

携带 `pluginName`（模型名）、`pluginVersionId`、`currentPluginVersion`、`status`、`progress`、`pauseErr` 等字段，经 `ModelDownloadCallback` 异步回调到服务。

回调契约：

- 回调可能来自**任意线程**，且可能在任务取消、失败、释放之后**迟到**。
- 适配器必须最终为每个已启动的传输给出一个终态回调（成功、失败、暂停、取消之一），否则槽位无法释放。服务因网络主动暂停而后端拒绝暂停请求时，服务会自己释放槽位。
- `pauseErr` 只在 `DOWNLOAD_PAUSE` 时有意义：填网络类错误码表示因网络暂停，0 表示没有网络原因。

## 5. 原生客户端接口（`MMSClient`）

所有方法返回 `int32_t` 错误码；服务代理为空时返回 `E_NULL_POINTER`（`UnregisterStatusCallback` 除外，视为成功）。

| 方法 | 入参检查 | 调用前的动作 | 成功后对自动恢复标志的影响 |
|---|---|---|---|
| `CheckUpdate(info, isUpdateAvailable)` | 名称为空 → `E_INVALID_PARAM` | — | 无 |
| `RegisterStatusCallback(info, cb)` | 名称为空 → `E_INVALID_PARAM`；回调为空 → `E_NULL_POINTER` | — | 把模型加入周期更新检查的名单 |
| `UnregisterStatusCallback(info)` | 名称为空 → `E_INVALID_PARAM` | — | 名单为空时停止周期检查 |
| `GetInstallInfo(name, info)` | 名称为空 → `E_INVALID_PARAM` | — | 无 |
| `GetModelList(infos)` | 无 | — | 无 |
| `CleanModel(info)` | 名称为空或超过 256 字节 → `E_INVALID_PARAM` | — | 无 |
| `Download(info)` | 同上 | 按模型登记 SDK 内部回调 | 标记为可自动恢复，清除业务停止标志 |
| `DownloadByCaller(info, pid, tokenId)` | 同上 | 同上 | 同 `Download` |
| `DownloadByAuth(info, authResult)` | 名称为空 → `E_INVALID_PARAM`；**不校验 `authResult` 范围**，交服务端 | 同上 | 同意为可自动恢复（记住授权结果）；拒绝则标记为业务停止 |
| `Pause(info)` / `Cancel(info)` | 同上 | 同上 | 标记为业务停止 |
| `Resume(info)` | 同上 | 同上 | 标记为可自动恢复，清除授权下载标志（之后按普通 `Download` 恢复） |
| `ReportModelUsage(name)` | 名称为空或超过 256 字节 → `E_INVALID_PARAM` | — | 无 |

`MAX_MODEL_NAME_LENGTH = 256`、`DEFAULT_UNLOAD_TIME = 10`、`MAX_UNLOAD_TIME = 30` 定义在 `interfaces/innerkits/mms_client.h`。其中两个卸载时间常量在仓内除此之外没有引用，服务端实际使用的是 `mms_ffrt.cpp` 中自己的 30 秒常量。

### 5.1 客户端的自动恢复

客户端为每个模型维护以下标志（`ClientModelInfo`）：

| 标志 | 含义 |
|---|---|
| `isTriggerDownload` | 该模型的下载允许 SDK 自动重新发起。收到 `DOWNLOADING` 状态或 `MANAGE_USER_AGREE` 时置真；收到失败终态（非网络原因）或 `READY` 时置假 |
| `isStoppedByBusiness` | 业务调用了暂停、取消或提交了拒绝授权。置位期间不能再把模型标记为可自动恢复 |
| `isAuthDownload`、`authResult` | 下载由 `DownloadByAuth` 发起，以及当时的授权结果；恢复时用同一结果再次调用 `DownloadByAuth` |
| `userId` | 发起下载时的活动用户；恢复时活动用户已变化则跳过 |
| `resumeCount` | 服务死亡后已自动恢复的次数，最多 3 次 |

| 触发事件 | 行为 |
|---|---|
| 网络恢复 | 对活动用户名下、允许恢复、未被业务停止的模型，延迟 1 毫秒后重新发起下载 |
| 服务死亡 | 10 秒后重新获取服务代理，然后按上述规则恢复，每个模型最多 3 次 |
| 服务卸载 | 只清除本地代理，不触发恢复 |

**不恢复的情况**：业务暂停、业务取消、`DownloadByAuth(DENIED)` 之后；活动用户已变化；恢复次数用尽。

### 5.2 客户端的周期更新检查

| 项 | 值 |
|---|---|
| 定时器名 | `StartAutoCheckUpdate` |
| 间隔 | 12 小时 |
| 范围 | 通过 `RegisterStatusCallback` 登记的模型 |
| 行为 | 逐个调用 `CheckUpdate`；有新版本时以错误码 0 回调业务，状态为 `NEED_UPDATE` |
| 停止 | 登记的模型全部注销时取消 |

## 6. NAPI 接口（`@ohos.data.modelManager`）

模块名 `data.modelManager`。除 `onModelStatusChange`、`offModelStatusChange` 外都返回 Promise。

| 接口 | JS 签名 | 参数校验（失败抛 401） | 内部调用 |
|---|---|---|---|
| `checkModelUpdate` | `(modelInfo: ModelInfo) => Promise<boolean>` | `ParseModelInfo` | `CheckUpdate`；有更新时 resolve `true` |
| `getInstallModelInfo` | `(modelName: string) => Promise<ModelStatusInfo>` | 名称为字符串，1 ~ 256 字节 | `GetInstallInfo` |
| `getModelList` | `() => Promise<ModelStatusInfo[]>` | 无 | `GetModelList` |
| `cleanModel` | `(modelInfo: ModelInfo) => Promise<void>` | `ParseModelInfo` | `CleanModel` |
| `downloadModel` | `(modelInfo: ModelInfo) => Promise<void>` | `ParseModelInfo` | `Download` |
| `downloadWithAuthorization` | `(modelInfo: ModelInfo, authResult: DownloadAuthResult) => Promise<void>` | 参数个数为 2；`authResult` 是 0 ~ 2 的整数；`ParseModelInfo` | `DownloadByAuth` |
| `pauseDownload` / `resumeDownload` / `cancelDownload` | `(modelInfo: ModelInfo) => Promise<void>` | `ParseModelInfo` | `Pause` / `Resume` / `Cancel` |
| `reportModelUsage` | `(modelName: string) => Promise<void>` | 名称为字符串，1 ~ 256 字节 | `ReportModelUsage` |
| `onModelStatusChange` | `(modelName: string, callback) => void` | 名称为字符串，1 ~ 256 字节；回调是函数 | 订阅 |
| `offModelStatusChange` | `(modelName?: string, callback?) => void` | 名称若给出必须是字符串；回调若给出必须是函数 | 取消订阅 |

`ModelInfo` 的字段规则（`ParseModelInfo`）：`modelName` 必填，1 ~ 256 字节；`modelVersion` 可选，不超过 64；`modelPath` 可选，不超过 1024；`modelSize` 可选，必须是有限非负数；`modelId` 可选，不超过 256；`extParam` 可选，不超过 4096。

导出的枚举对象：`ModelStatus`（0 ~ 13）、`DownloadAuthResult`（`DENIED`、`AUTHORIZED`、`AUTHORIZED_WLAN`）。

### 6.1 订阅规则

| 规则 | 说明 |
|---|---|
| 重复订阅 | 同一环境下，同一模型已登记了完全相同的回调函数时，直接返回成功 |
| 登记顺序 | 先创建线程安全函数和引用并记录，再向服务注册；注册失败时撤销记录、删除引用 |
| 服务侧注册 | 该模型的第一个订阅者触发 `MMSClient::RegisterStatusCallback`；失败时移除订阅者并抛出错误 |
| 取消订阅 | 不指定模型名时移除当前环境下全部订阅；指定模型名但不指定回调时移除该模型的全部订阅 |
| 未订阅过的模型 | 取消订阅时先用 `GetInstallInfo` 判断模型是否存在：返回「未安装」视为成功，其余错误码经映射后抛出 |
| 回调线程 | 服务回调 → 线程安全函数（非阻塞）→ JS 线程中调用业务回调 |

状态回调对象 `ModelStatusInfo` 的字段：`modelName`、`modelVersion`、`modelPath`、`modelSize`、`modelId`、`extParam`、`status`、`progress`、`isEnabled`，以及 `errorCode`（仅在服务给出的错误码大于 0 时存在，值为映射后的公共错误码）。

## 7. ANI 接口（`@ohos.data.modelManager`）

IDL 为 `ohos.data.modelManager.taihe`，实现在 `ohos.data.modelManager.impl.cpp`。接口名、参数和权限要求与 NAPI 相同，全部返回 Promise（订阅接口除外）。

与 NAPI 的差异：

| 项 | NAPI | ANI |
|---|---|---|
| 入口检查 | 801 → 202 → 201 | 相同 |
| 模型名 | 1 ~ 256 字节 | 相同 |
| 可选字符串长度 | 超限时抛 401 | 相同 |
| `modelSize` | 必须是有限非负数 | 类型为 `Optional<i64>`，直接转换为无符号整数，**不检查负数** |
| `authResult` | 校验 0 ~ 2 | 强类型枚举，直接转换，不做范围校验 |
| 订阅记录的写入时机 | 先记录，失败时回滚 | 服务注册成功后才记录 |
| `offModelStatusChange` 的模型名非法 | 抛 401 | 静默返回 |
| `getInstallModelInfo` 失败 | Promise 拒绝 | Promise 拒绝 |

## 8. 错误码规格

### 8.1 服务端错误码（`common/include/mms_error_code.h`）

错误码为 `int32_t`，按「模块基址 + 分层偏移 + 序号」划分：

```
基址   MMS_ERR_OFFSET = ErrCodeOffset(SUBSYS_DISTRIBUTEDDATAMNG, 0x0E)   = 0x01AE0000
分层   0x0000 公共 (28180480)   0x1000 服务层 (28184576)   0x2000 调度层   0x3000 管理层 (28192768)   0x4000 适配层
```

调度层和适配层目前没有任何枚举值。

**公共层**（`E_OK = 0`、`E_FAULT = 1` 单独定义）：

| 名称 | 数值 | 名称 | 数值 |
|---|---|---|---|
| `E_NULL_POINTER` | 28180480 | `E_TASK_NOT_FOUND` | 28180497 |
| `E_INVALID_PARAM` | 28180481 | `E_WLAN_UNAVAILABLE` | 28180498 |
| `E_MALLOC_FAILED` | 28180482 | `E_WLAN_SWITCH_CLOSE` | 28180499 |
| `E_INIT_FAILED` | 28180483 | `E_NETWORK_UNAVAILABLE` | 28180500 |
| `E_NOT_INIT` | 28180484 | `E_ZIP_FAULT` | 28180501 |
| `E_MODEL_LOAD_FAILED` | 28180485 | `E_NO_PERMISSION` | 28180502 |
| `E_MODEL_REQUEST_FAILED` | 28180486 | `E_SERVICE_DIE` | 28180503 |
| `E_TOO_MANY_REQUESTS` | 28180487 | `E_TIMEOUT_OVERFLOW` | 28180504 |
| `E_TIMER_TASK_NOT_FOUND` | 28180488 | `E_START_TIMER_FAILED` | 28180505 |
| `E_NOT_REGISTER_CALLBACK` | 28180489 | `E_DESTROY_TIMER_FAILED` | 28180506 |
| `E_MODEL_NOT_SUPPORT` | 28180490 | `E_INVALID_STATE` | 28180507 |
| `E_TASK_PAUSED` | 28180491 | `E_HASH_MISMATCH` | 28180508 |
| `E_BAD_INTERNET` | 28180492 | `E_NO_MORE_TASKS` | 28180509 |
| `E_VERIFY_FAILED` | 28180493 | `E_MODEL_INCOMPATIBLE` | 28180510 |
| `E_UNINSTALL_FAILED` | 28180494 | `E_MODEL_VERIFY_FAILED` | 28180511 |
| `E_NO_DISK_SPACE` | 28180495 | `E_DIRECTORY_CREATE_FAILED` | 28180512 |
| `E_MODEL_NOT_FOUND` | 28180496 | `E_MODEL_MODEL_INVALID_STATUS` | 28180513 |
| | | `E_MODEL_IN_USE` | 28180514 |

**服务层**：`SERVICE_E_IPC_WRITE_FAILED` ~ `SERVICE_E_IPC_RESPOND_FAILED`，28184576 ~ 28184580。

**管理层**中与接口行为直接相关的取值：

| 名称 | 数值 | 出现场景 |
|---|---|---|
| `MANAGE_E_INVALID_MODEL_TYPE` ~ `MANAGE_E_MODEL_NO_NEW_VERSION` | 28192768 ~ 28192774 | `MANAGE_E_MODEL_TYPE_NOT_FOUND`（28192771）、`MANAGE_E_MODEL_NOT_PRE_INSTALL`（28192773）、`MANAGE_E_MODEL_NO_NEW_VERSION`（28192774） |
| `MANAGE_E_LOAD_IN_INIT` ~ `MANAGE_E_UNLOAD_INVALID_STATE` | 28192775 ~ 28192780 | `MANAGE_E_BUSY`（28192779，目录锁被占用） |
| `MANAGE_E_FILE_OPEN_FAILED` ~ `MANAGE_E_INVALID_FILE_PATH` | 28192781 ~ 28192784 | 文件读写 |
| `MANAGE_E_JSON_PARSE_ERROR` ~ `MANAGE_E_MISSING_REQUIRED_FIELD` | 28192785 ~ 28192792 | 清单解析 |
| `MANAGE_E_SHA256_*` | 28192793 ~ 28192795 | 哈希计算 |
| `MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND` ~ `MANAGE_E_MODEL_DOWNLOAD_STATE_CHANGE` | 28192796 ~ 28192806 | `MANAGE_E_MODEL_INVALID_STATUS`（28192799）、`MANAGE_E_MODEL_INSTALLING`（28192800）、`MANAGE_E_MODEL_INSTALL_FAILED`（28192801）、`MANAGE_E_MODEL_COPY_FAILED`（28192802）、`MANAGE_E_MODEL_DOWNLOAD_FAILED`（28192803）、`MANAGE_E_MODEL_SET_STATUS_FAILED`（28192804） |
| `MANAGE_E_PLUGIN_*` | 28192807 ~ 28192811 | 插件下载 |
| `MANAGE_E_CLOUD_ROM_*` | 28192812 ~ 28192822 | 整包下载 |
| `MANAGE_E_MODEL_COMPILE_FAILED` | 28192823（`+55`） | 在线编译失败 |
| `ERR_MODEL_NOT_FOUND` ~ `ERR_INVALID_MODEL_CONFIG` | 28192968 ~ 28192980（`+200` 起） | 运行时 |
| `MANAGE_E_USER_DENIED` | 28193018（`+250`） | 用户拒绝授权 |
| `MANAGE_USER_AGREE` | 28193019 | 用户同意授权 |
| `MANAGE_E_START_DIALOG_FAILED` ~ `MANAGE_E_WINDOW_NOT_FOCUS` | 28193020 ~ 28193022 | 拉起弹窗失败、无窗口、窗口无焦点 |
| `MANAGE_E_WAITING_AUTH` | 28193023 | 等待用户授权 |
| `MANAGE_E_USER_SWITCH_PAUSED` | 28193024 | 用户切换导致暂停 |

`IsNetworkError(errCode)` 对以下四个值返回真：`E_BAD_INTERNET`、`E_WLAN_UNAVAILABLE`、`E_WLAN_SWITCH_CLOSE`、`E_NETWORK_UNAVAILABLE`。客户端据此区分「因网络暂停、可自动恢复」和「真正的失败」。

规则：

- 新增错误码在所属分层的**末尾追加**，不得插入或复用已删除的取值。
- 管理层存在用固定偏移定义的项（`+55`、`+200`、`+250`），追加普通项时不得越过这些偏移。
- `MANAGE_E_MODEL_COMPILE_FAILED == 0x01AE3037` 由 `static_assert` 固定。

### 8.2 ArkTS 公共错误码（`sdk/napi/include/modelmanager_public_error.h`）

通用码：`201` 无权限、`202` 非系统应用、`401` 参数错误、`801` 设备类型不支持。

模块码为 `370` 开头：

| 常量 | 数值 | 含义 |
|---|---|---|
| `MMS_INTERNAL_SERVICE_ERROR` | 37001001 | 内部服务错误（兜底） |
| `MMS_MODEL_PROCESS_ERROR` | 37001002 | 模型处理失败 |
| `MMS_MODEL_NOT_FOUND` | 37002001 | 模型不存在 |
| `MMS_MODEL_NOT_PREINSTALLED` | 37002002 | 模型未安装 |
| `MMS_MODEL_NOT_SUPPORTED` | 37002003 | 模型不支持 |
| `MMS_NO_NEW_VERSION` | 37002004 | 没有新版本 |
| `MMS_INVALID_STATE` | 37003001 | 当前状态不允许操作 |
| `MMS_TASK_NOT_FOUND` | 37003002 | 下载任务不存在 |
| `MMS_WLAN_AUTO_DOWNLOAD_DISABLED` | 37003003 | WLAN 自动下载开关关闭 |
| `MMS_NETWORK_UNAVAILABLE` | 37003004 | 网络不可用 |
| `MMS_NO_DISK_SPACE` | 37003005 | 磁盘空间不足 |
| `MMS_WLAN_UNAVAILABLE` | 37003006 | WLAN 不可用 |
| `MMS_MODEL_IN_USE` | 37003007 | 模型正在使用 |
| `MMS_WAITING_AUTH` | 37004001 | 等待下载授权 |
| `MMS_USER_DENIED` | 37004002 | 用户拒绝下载 |
| `MMS_USER_AGREED` | 37004003 | 用户同意下载 |

### 8.3 服务端错误码到 ArkTS 错误码的映射（`MapMmsErrorToPublic`）

| 服务端错误码 | ArkTS 错误码 |
|---|---|
| `E_OK` | 0 |
| `E_NO_PERMISSION` | 201 |
| `E_INVALID_PARAM` | 401 |
| `E_MODEL_NOT_SUPPORT` | 37002003 |
| `E_MODEL_NOT_FOUND`、`MANAGE_E_MODEL_TYPE_NOT_FOUND` | 37002001 |
| `MANAGE_E_MODEL_NOT_PRE_INSTALL` | 37002002 |
| `MANAGE_E_MODEL_NO_NEW_VERSION` | 37002004 |
| `MANAGE_E_WAITING_AUTH` | 37004001 |
| `MANAGE_E_USER_DENIED` | 37004002 |
| `MANAGE_USER_AGREE` | 37004003 |
| `E_INVALID_STATE`、`E_TASK_PAUSED`、`MANAGE_E_MODEL_INVALID_STATUS`、`MANAGE_E_MODEL_INSTALLING` | 37003001 |
| `E_MODEL_IN_USE` | 37003007 |
| `E_TASK_NOT_FOUND`、`MANAGE_E_LOCAL_PLUGIN_TASK_NOT_FOUND` | 37003002 |
| `E_BAD_INTERNET`、`E_NETWORK_UNAVAILABLE` | 37003004 |
| `E_NO_DISK_SPACE` | 37003005 |
| `E_WLAN_UNAVAILABLE` | 37003006 |
| `E_WLAN_SWITCH_CLOSE` | 37003003 |
| 模型处理类（加载、校验、解压、文件、清单、插件、整包、运行时等约 60 个） | 37001002 |
| 其余全部 | 37001001 |

映射顺序：通用码 → 配置类 → 下载状态类 → 模型处理类列表 → 兜底 `37001001`。没有单独映射的错误码（例如 `MANAGE_E_USER_SWITCH_PAUSED`、`MANAGE_E_MODEL_COMPILE_FAILED`、`E_NOT_INIT`）都会落到 `37001001`。

新增服务端错误码如需对用户有明确含义，必须同步修改映射表，否则按内部错误呈现。`MMS_MODEL_IN_USE`（37003007）在错误消息表中没有条目，使用默认消息。

### 8.4 磁盘空间预检

| 项 | 规则 |
|---|---|
| 位置 | 下载前和恢复前各一次（`CheckDiskSpaceBeforeDownload`）；解压时再检查一次，按 500 MB 的上限计算所需空间，与真实包大小无关 |
| 所需空间 | 模型包大小 × 2 + 500 MB − 已下载部分。包大小未知，或包大小超过 500 MB 时跳过预检 |
| 判定 | 对下载路径最近一级存在的目录做 `statvfs`，可用空间小于所需空间即不足 |
| 失败 | `E_NO_DISK_SPACE`（ArkTS 37003005），同步返回，不入队 |

## 9. 云端模型仓协议

设备通过只读描述文件获取服务器地址：

```json
{ "serverBaseUrl": "https://gitcode.com/api/v5/repos/openharmony-models/MMS_Model_Repository/raw/" }
```

服务端按以下相对路径访问：

| 路径 | 内容 |
|---|---|
| `support_models.json` | 支持模型清单，顶层为 `modellist[]` |
| `models/<模型名>/<主版本>/version.json` | 版本描述（版本号、校验和、包大小等） |
| `models/<模型名>/<主版本>/` 下的 ZIP | 模型包，整包 SHA-256 必须与 `checksum` 一致 |

清单字段：`modelName`、`otaPath`、`romPath`、`modelFiles`、
`modelVersionCode`、`modelEnable`、`serviceName`、`usingServices`、`cloudVersion`、`modelId`、
`romInstall`、`modelType`、`updateType`、`network`、`idleDownload`、`agingDays`、`isSystemBasic`、`needsCompile`。

本地相关文件：

| 文件 | 用途 |
|---|---|
| `/system/etc/dcas/dcas_model_list.json` | 本地配置后端的模型清单（只读） |
| `install_models.json` | 由云端清单生成并刷新的本地权威清单 |
| `model_ota_config.json` / `model_ota_config_backup.json` | 已安装模型的 OTA 记录及其备份 |
| preference `mms_cloud_refresh_time` | 上次云端刷新时间 |
| preference `mms_install_version_<模型名>` | 已安装版本基线 |
| preference `dcasModelStatus`，键为模型名 | 模型状态 |
| preference `mmsModelTelemetry`、`mmsModelLastUsed`、`dcasModelInstallSize` | 遥测缓存、最近使用时间、安装大小 |

版本规则（`model_version_utils.cpp`）：

| 规则 | 内容 |
|---|---|
| 格式 | `v` 或 `V` 加 2 ~ 3 段纯数字，分隔符为 `.` 或 `_`，不可混用 |
| 缺省补丁号 | `v1.2` 的补丁号为 0；`v0.0.0` 表示未安装 |
| 目录名 | `v<主>_<次>_<补丁>` |
| 比较 | 依次比较主、次、补丁号 |
| 下载目标 | 已安装模型的主版本大于 0 时取同主版本的最新版本，否则取全局最新版本 |
| 「有更新」 | 同一主版本内存在更新的次版本或补丁号 |

## 10. 安全规格（现状）

| 项 | 现状 |
|---|---|
| 模型包完整性 | 协议要求整包 SHA-256 与清单 `checksum` 一致。实现上：HTTPS 包由适配器在下载后校验，管理器解压前不重复校验；PLUGIN 包由管理器在解压前校验（拿不到校验值时跳过），并由适配器的 `VerifyPluginPackage` 校验签名。校验值与模型包来自同一云端仓，**没有独立的签名来源**，只能防传输损坏 |
| 插件包 | `VerifyPluginPackage` 由适配器实现签名校验 |
| 授权结果来源 | `DownloadByAuth` 只校验权限，不校验调用方是否为弹窗应用或业务应用；弹窗回传的 `NotifyAuthResult` 只比对 bundleName |
| 失败重试 | 传输失败即 `DOWNLOAD_FAILED`，服务端不自动重试；SDK 在网络恢复或服务重启后可自动重新发起，业务也可显式 `Resume` |
| 并发 | 编译期常量 `MMS_MAX_CONCURRENT_DOWNLOADS`，代码默认值为 **1**，只能通过编译宏覆盖，不支持运行时配置 |
| 云端服务器 | 仅支持单一 `serverBaseUrl` |
| 删除保护 | 清理和老化对安装目录加独占锁；运行中模型的共享锁由仓外的运行时扩展负责 |
