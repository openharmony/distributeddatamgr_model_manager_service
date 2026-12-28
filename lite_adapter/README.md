# Model Manager Service — liteos_a（小系统）适配

本目录是模型管理服务在 **liteos_a（小系统）** 上的实现，与 **L2（标准系统）**
共用同一份下载/更新业务核心，仅在"平台能力"和"进程/IPC 形态"上做隔离适配。

- L2：`SystemAbility` + C++ Binder（`ipc_core`），产物 `libmms_service*.so` / `libmms_client.z.so`
- liteos_a：`samgr_lite` + `ipc_single`（C IPC），产物可执行 `dcas_service_lite` + `libmms_client.so`

## 1. 设计原则

1. **业务核心零改动复用**：下载调度、文件/配置/版本管理、状态机、ZIP 解压、HTTPS
   下载链路等通用 `.cpp` 不复制、不 fork，liteos_a 直接编译同一份源码。
2. **平台差异通过"同名头垫片 + 替换实现"隔离**：liteos_a 缺失的标准系统库（ffrt、
   Preferences、ipc_core、c_utils、OpenSSL、Common Event 等）由
   `lite_adapter/compat`（同名头）和 `lite_adapter/port`（替换实现）承接，业务源码无需修改。
3. **形态外壳完全隔离**：服务进程注册、跨进程 IPC 的编解码与服务端/客户端放在
   `lite_adapter/service`、`lite_adapter/ipc`、`lite_adapter/client`，L2 仍走自己的 `services/`、`client/`。
4. **构建期选择**：所有既有 `BUILD.gn` 仅加 `if (defined(ohos_lite))` 形态守卫，
   L2 构建逻辑与行为不变。

## 2. 目录结构

```
lite_adapter/
├── BUILD.gn                 # liteos_a 全部 target（core / service / client / test / 云配置）
├── compat/include/          # ① 同名头垫片：顶替 L2 标准系统头
│   ├── errors.h             #    ErrCode / ErrCodeOffset / 子系统号
│   ├── hilog/log.h          #    HILOG_IMPL -> printf（归一化 %{public} 占位符）
│   ├── parcel.h             #    Parcel/Parcelable（内存 buffer 最小实现）
│   ├── refbase.h            #    sptr/wptr/RefBase（侵入式智能指针）
│   ├── iremote_broker.h / iremote_object.h
│   ├── ipc_skeleton.h       #    IPCSkeleton/Ashmem（含 ipc_single C 头）
│   ├── ffrt.h               #    ffrt::mutex/queue/task_handle -> std::thread
│   ├── preferences_helper.h #    NativePreferences -> 行文本文件 KV
│   ├── parameters.h         #    C++ GetParameter 包装 -> 真实 libbegetutil C API
│   ├── openssl/sha.h        #    OpenSSL SHA256 -> mbedtls（适配器用）
│   ├── imodel_status_callback.h / model_status_callback_stub.h
│   ├── imodel_manager_service.h
│   ├── system_ability_status_change_stub.h / system_ability_load_callback_stub.h
│   ├── model_auth_manager.h     # 鉴权弹窗桩（HTTPS 直接放行）
│   ├── mms_event_subscriber.h   # Common Event 桩（userId 恒 0）
│   └── lite_ipc_native.h        # 聚合真实 ipc_single/samgr_lite C 头
├── port/                    # ② 平台能力替换实现（与 L2 同名头、同签名）
│   ├── mms_ffrt_lite.cpp            # 定时器：FFRT -> std::thread；无 SA 按需卸载
│   ├── mms_sha256_lite.cpp          # SHA256：mbedtls
│   ├── common_utils_lite.cpp       # 经 Wi-Fi SDK 查连接状态
│   ├── mms_wifi_event_lite.cpp     # 注册 wifi_sdk 连接事件回调并转发给事件管理器
│   ├── mms_event_subscriber_lite.cpp
│   ├── mms_auth_lite.cpp
│   ├── model_xml_parser_lite.cpp    # libxml2 桩（云模型走 JSON）
│   ├── http_download_adapter_lite.cpp   # HTTPS 下载校验服务器证书用的 CA 证书包路径
│   └── file_utils_disk_space_lite.cpp   # 安装前的空间检查：按包内容计算所需空间
├── ipc/                     # ③ 跨进程 IPC（ipc_single）
│   ├── mms_ipc_code.h             # 命令码/服务名
│   ├── mms_codec.h                # ModelDownloadInfo <-> IpcIo 编解码
│   ├── mms_lite_status_callback.h/.cpp  # 服务端回调注册表（SvcIdentity）
├── service/                 # ④ liteos_a 服务进程
│   ├── dcas_lite_main.cpp          # samgr_lite INHERIT_SERVICE + main
│   ├── mms_lite_server_handler.h/.cpp  # 8 个命令 -> ModelFileManager
│   └── mms_lite_status_bridge.cpp  # IModelStatusCallback -> IPC 推送桥
├── client/                  # ⑤ liteos_a 客户端 SDK（与 L2 同 API）
    ├── mms_client_lite.cpp         # 实现 mms_client.h 全部公共方法
    ├── mms_model_status_callback_lite.cpp
    ├── mms_lite_client_dispatcher.h
    ├── mms_lite_client.h
    └── mms_client_test.cpp         # 上机自测可执行
├── test/host/                # ⑥ 编译机 host 单元测试（版本解析等纯逻辑）
└── docs/                    # 适配说明与测试指引
```

下载适配器（HTTPS 下载、断点续传）的源码在本仓 `framework/native/model_download_adapter/`，
与 L2 共用同一份源码（libcurl + mbedtls），在 liteos_a 上直接编译进 `libmms_lite_core.a`
（见 §3）。服务经 `MmsExtendLoader` 直接调用工厂符号
`CreateModelDownloadAdapter`/`DestroyModelDownloadAdapter` 获取适配器实例，运行时不加载
独立的适配器动态库。

## 3. 通用代码（liteos_a/L2 共享，零改动）

下列 L2 业务源文件被 liteos_a 直接编译进 `libmms_lite_core.a`：

| 源文件 | 职责 |
|---|---|
| `framework/.../model_download_manager.cpp` | 下载调度、任务队列、状态机 |
| `framework/.../model_file_manager.cpp` | 落盘、版本比较、下载入口、回调分发 |
| `framework/.../model_config_manager.cpp` | 配置后端选择（本地/云） |
| `framework/.../local_config_manager.cpp` | JSON 模型清单（cJSON） |
| `framework/.../model_status_manager.cpp` | 状态持久化 |
| `framework/.../cloud_config_manager.cpp` | HTTPS 拉取云描述符（liteos_a 用 libcurl） |
| `framework/.../adapter_factory.cpp` | 下载适配器工厂（`CreateModelDownloadAdapter` / `DestroyModelDownloadAdapter`） |
| `framework/.../http_download_adapter.cpp` | 内置 HTTPS 下载适配器（断点续传、暂停/取消、SHA-256 校验） |
| `framework/.../model_version_utils.cpp` | 纯 C++ 版本解析/比较 |
| `utils/src/file_utils.cpp` | POSIX + std::filesystem；安装前的空间检查规则按平台实现（见 §4.1） |
| `utils/src/mms_zip_extractor.cpp` | minizip 解压 |
| `utils/src/mms_extend_loader.cpp` | 直接绑定内置下载适配器的工厂符号（不使用 dlopen） |
| `framework/.../preference_manager.cpp` | 偏好接口（底层经垫片换文件 KV） |

**对外 API 头两形态完全一致**：`interfaces/innerkits/mms_client.h`、
`model_download_info.h`、`model_runtime_types.h`、`interfaces/adapter/*`、
`common/include/common.h`、`mms_error_code.h`。

> liteos_a 以 `-std=c++17` 编译通用代码（`std::filesystem` 等）。

## 4. 隔离代码（仅 liteos_a）

### 4.1 平台能力映射（compat + port）

| 能力 | L2（标准） | liteos_a |
|---|---|---|
| 并发/定时 | FFRT | `ffrt.h` 垫片（std::thread）+ `mms_ffrt_lite.cpp` |
| 智能指针/错误码 | c_utils RefBase/errors.h | `refbase.h` / `errors.h` 垫片 |
| 持久化 | NativePreferences | `preferences_helper.h` 文件 KV 垫片 |
| 哈希 | OpenSSL | mbedtls（`mms_sha256_lite.cpp` / `openssl/sha.h`） |
| 解压 | zlib(minizip) | lite zlib（内置 minizip） |
| HTTP | libcurl（OpenSSL 后端） | libcurl（mbedtls 后端） |
| JSON | cJSON | lite cJSON |
| 日志 | HiLog | printf 垫片 |
| 系统参数 | sysparam | 真实依赖 init 部件 `libbegetutil`（C++ 包装内部调 C `GetParameter`） |
| 网络可达性 | wifi_device C++ SDK（WifiDevice::IsConnected） | Wi-Fi SDK 的 lite 实现 `wifi:wifi_sdk`（samgr_lite/ipc_single） |
| Wi-Fi 连接事件 | Common Event Service | `wifi:wifi_sdk` 的 `RegisterCallBack`/`OnWifiConnectionChanged` 转发（`lite_adapter/port/mms_wifi_event_lite.cpp`） |
| 公共事件/多用户 | Common Event Service | 事件桩，userId 恒 0 |
| 鉴权弹窗 | Ability/AccessToken | 鉴权桩，HTTPS 直接放行 |
| XML（PLUGIN） | libxml2 | 桩（云模型走 JSON） |
| 安装前的空间检查 | 固定规则：所需空间 = 2 × 模型大小上限 + 500 MB 预留 − 已下载部分（`utils/src/file_utils_disk_space.cpp`） | 按包内容计算：ZIP 包各条目解压后大小之和 + 1 MB 余量（`lite_adapter/port/file_utils_disk_space_lite.cpp`），空闲空间不小于该值就安装 |

安装前的空间检查由 `FileUtils::GetRequiredDiskSpace()`（声明在 `utils/include/file_utils.h`）按平台实现。
标准系统保持固定规则：所需空间 = 2 × 模型大小上限 + 500 MB 预留 − 已下载部分
（`utils/src/file_utils_disk_space.cpp`）。liteos_a 的存储小，改为按包内容计算：读取 ZIP 包的
中央目录，各条目解压后大小之和加 1 MB 余量（`lite_adapter/port/file_utils_disk_space_lite.cpp`）；
空闲空间不小于该值就直接安装，否则返回 `E_NO_DISK_SPACE`，不写入任何文件。模型大小上限
（`MAX_EXTRACT_SIZE`）在小系统上不参与空间判断。

### 4.2 IPC 与进程形态

| | L2 | liteos_a |
|---|---|---|
| 服务注册 | C++ `SystemAbility` + sa_profile | samgr_lite `INHERIT_SERVICE`/`SYSEX_SERVICE_INIT` |
| IPC 机制 | C++ Binder（IDL 生成 stub/proxy） | `ipc_single` C API（`IClientProxy::Invoke`） |
| 服务端 | `services/src/model_manager_service.cpp` | `lite_adapter/service/*` |
| 客户端 | `client/src/mms_manager.cpp` | `lite_adapter/client/mms_client_lite.cpp` |
| 回调 | `sptr<IModelStatusCallback>` Binder 死亡通知 | 客户端注册 `SvcIdentity`，服务端 `SendRequest` 反向推送 |
| 进程模型 | sa_main 宿主 .so | 独立可执行 `dcas_service_lite`（init `start`） |

liteos_a IPC 命令（`lite_adapter/ipc/mms_ipc_code.h`）：`CHECK_UPDATE`、
`REGISTER/UNREGISTER_STATUS_CALLBACK`、`GET_INSTALL_INFO`、`DOWNLOAD`、
`PAUSE`、`RESUME`、`CANCEL`，外加服务端→客户端的 `STATUS_CHANGED` 推送。
`ModelDownloadInfo` 的 8 个字段在 `mms_codec.h` 中与 `IpcIo` 互转。

## 5. 构建与打包

- 既有 `BUILD.gn`/`test/**`/`etc/**` 用 `if (defined(ohos_lite)) { 空 group }
  else { 原有 L2 定义 }` 守卫；L2 行为不变（wukong100 已回归通过）。
- `bundle.json` 的 `adapted_system_type` 为 `standard`、`small`；liteos_a 的入口是 sub_component
  `lite_adapter:mms_lite`（`lite_component("mms_lite")`，包含 `mms_lite_core`、`mms_client_lite`、
  `dcas_service_lite`、`mms_client_test`、`mms_lite_cloud_config`、
  `mms_lite_ca_bundle` 六个 feature）。
- 下载适配器已在本仓内（见 §3），产品接入本组件只需要：在 `distributeddatamgr` 子系统加入
  `model_manager_service` 一个部件（并在 `communication` 子系统启用 `wifi` 部件，见 §6）；
  在 init cfg 中增加 `dcas_service_lite` 的服务条目，服务才会随系统启动。
- 构建产物（以产品 `ipcamera_hispark_taurus_linux` 为例）位于输出目录
  `out/hispark_taurus/ipcamera_hispark_taurus_linux/`。镜像中的位置由产品 `fs.yml` 的目录映射决定
  （`hispark_taurus_linux` 的 `fs.yml`：`bin`→`/bin`、`usr/lib`→`/usr/lib`、`system`→`/system`）：

  | 输出目录中的位置 | 内容 | 镜像中的位置 |
  |---|---|---|
  | `bin/dcas_service_lite` | 服务进程 | `/bin/dcas_service_lite` |
  | `bin/mms_client_test` | 命令行自测程序 | `/bin/mms_client_test` |
  | `libmms_client.so`（输出目录根目录；打包脚本 `build/ohos/packages/fs_process.py` 在生成镜像前把这类库文件移入 `usr/lib`） | 客户端 SDK | `/usr/lib/libmms_client.so` |
  | `system/etc/cloud_config/mms_cloud_server.json`（target `mms_lite_cloud_config`） | 云端服务器描述符 | `/system/etc/cloud_config/mms_cloud_server.json` |
  | `system/etc/ssl/certs/cacert.pem`（target `mms_lite_ca_bundle`） | HTTPS 下载校验服务器证书用的 CA 根证书包（curl 源码自带的 `cacert.pem`） | `/system/etc/ssl/certs/cacert.pem` |

CA 根证书包用于 HTTPS 下载时的服务器证书校验。小系统的 libcurl（mbedTLS 后端）没有内置默认的证书包路径，
小系统也没有证书管理部件，因此组件把证书包随镜像安装。下载适配器通过 `HttpDownloadAdapter::GetCaBundlePath()`
向平台实现查询证书包路径，再用 `CURLOPT_CAINFO` 指定该文件：小系统的实现在
`lite_adapter/port/http_download_adapter_lite.cpp`；标准系统的实现在
`framework/native/model_download_adapter/src/http_download_adapter_ca.cpp`，返回空，
即使用 libcurl 自带的证书库，行为不变。

小系统上证书包的路径固定为 `/system/etc/ssl/certs/cacert.pem`。产品或三方可以把自有的证书包（PEM 格式的根证书）上传到该路径，替换镜像自带的文件；下载适配器在每次下载时从该路径读取证书包。该文件不存在或不可读时，适配器在日志中报错，服务器证书校验失败，下载以错误结束。

## 6. 网络策略

下载的网络条件只有一个：**Wi-Fi 实际连接**。组件中没有面向用户的"WLAN 自动下载"
开关，也不读取任何系统设置项。

- `lite_adapter/port/common_utils_lite.cpp::IsWifiConnected()` 直接调用 Wi-Fi SDK
  `OHOS::Wifi::WifiDevice::GetInstance(1120)->IsConnected()`，与 L2 用法一致；
  该 SDK 由 `wifi:wifi_sdk` 提供（标准 wifi 部件在 `ohos_lite` 下的
  `shared_library("wifi_sdk")`，其内部基于 samgr_lite/ipc_single 实现）。
  产品需在 `communication` 子系统启用 `wifi` 部件。
- `CheckWlanState()` 在 Wi-Fi 已连接时返回 `E_OK`，否则返回 `E_WLAN_UNAVAILABLE`，
  与 L2 行为一致；
- 组件不依赖 DataShare，也不链接 DataShare；
- 云端 HTTPS 下载在通用代码 `IsNetworkReady()` 中直接看真实连接
  （`UpdateType::HTTPS -> IsWifiConnected()`），因此 liteos_a 的下载门控即
  "Wi-Fi SDK 报告的真实连接状态"：Wi-Fi 已连接且业务调用下载接口时直接下载。

## 7. liteos_a 相比 L2 裁剪的能力

| 能力 | liteos_a 处理 |
|---|---|
| 多用户 | 去除，userId 恒 0 |
| 鉴权弹窗 / DownloadByAuth/Caller 交互 | 不实现，SDK 接口返回 `E_MODEL_NOT_SUPPORT`（见 §7.1） |
| PLUGIN / CLOUD_ROM(HOTA) 更新 | 配置层不产出、适配器返回 `E_MODEL_NOT_SUPPORT`（见 §7.1） |
| PLUGIN/XML 模型通道 | XML parser 为桩（云模型走 HTTPS+JSON） |
| 模型推理运行时 | 不在本组件范围（下载/更新独立） |

下载、暂停、恢复、取消、检查更新、安装信息查询、旧版本清理、SHA256 校验、
ZIP 解压与状态回调等**云端 HTTPS 下载/更新闭环能力在 liteos_a 完整保留**。

## 7.1 更新通道：liteos_a 仅实现 HTTPS（PLUGIN / HOTA 不支持）

模型更新在数据契约里有三类 `UpdateType`：`HTTPS`、`PLUGIN`（插件更新）、
`CLOUD_ROM`（HOTA 整包更新）。**liteos_a 只实现 HTTPS，PLUGIN/HOTA 接口不实现，
运行时返回不支持。** SDK 对外方法签名保持不变（源码可直接编译），仅内部行为不同。

裁剪采用"运行时不可达"，**不修改通用业务代码、不做编译期 fork**：

1. **配置层只产出 HTTPS**：liteos_a 安装了云服务器描述符
   `/system/etc/cloud_config/mms_cloud_server.json` 并定义 `MMS_USE_CLOUD_CONFIG`，
   `ModelConfigManager::InitModelConfig()` 据此只选择 `CloudConfigManager`，
   该后端构造的每个 `ModelConfig` 均为 `UpdateType::HTTPS`。
   - 即使描述符缺失而回退到本地后端，liteos_a 也不安装
     `/system/etc/dcas/dcas_model_list.json`、不产生 OTA 配置，本地后端解析为空，
     因此不会出现 PLUGIN/CLOUD_ROM 模型。
2. **下载适配器非 HTTPS 接口返回 `E_MODEL_NOT_SUPPORT`**
   （`framework/native/model_download_adapter/src/http_download_adapter.cpp`，liteos_a/L2 同一份源码）：
   - `CheckModelInfo()`（PLUGIN 版本查询）
   - `RegisterAutoUpgrade()`（插件自升级）
   - `Install()`（插件/整包安装）
   HTTPS 所需的 `Download` / `Pause` / `Cancel` / `Delete` / `GetUpdateInfo` 为具体实现；
   `RegisterDownloadCallback()` 保留为空实现（直接返回 `E_OK`，HTTPS 下载的回调经
   `Download()` 传入）。`IModelDownloadAdapter` 没有 `Resume`：上层的
   `ModelDownloadManager::Resume` 通过再次调用适配器的 `Download()` 从断点续传。
3. **客户端 SDK 鉴权下载入口返回不支持**（`lite_adapter/client/mms_client_lite.cpp`）：
   - `DownloadByCaller()` → `E_MODEL_NOT_SUPPORT`（依赖标准系统 caller/AccessToken）
   - `DownloadByAuth()` → `E_MODEL_NOT_SUPPORT`（依赖鉴权弹窗）
   - 两者方法签名保留，应用代码无需修改即可编译。
4. **liteos_a IPC 命令面不含插件/HOTA**：服务端 `lite_adapter/service` 只暴露
   `CHECK_UPDATE / DOWNLOAD / PAUSE / RESUME / CANCEL / GET_INSTALL_INFO /
   状态回调注册`，没有 Install/AutoUpgrade 等命令。
5. 通用 `.cpp` 中的 PLUGIN/CLOUD_ROM 分支仍被编译（保持 liteos_a/L2 同源、便于维护），
   但因配置层不会产出这些类型、适配器直接拒绝，这些路径在 liteos_a 永不执行，为死代码。

| 更新通道 | 数据契约 | liteos_a |
|---|---|---|
| HTTPS 云端下载 | `UpdateType::HTTPS` | ✅ 完整实现（curl + mbedtls） |
| 插件更新 | `UpdateType::PLUGIN` | ❌ 返回 `E_MODEL_NOT_SUPPORT` |
| HOTA 整包更新 | `UpdateType::CLOUD_ROM` | ❌ 不产出/不可达 |
| 鉴权下载 | `DownloadByAuth/DownloadByCaller` | ❌ 返回 `E_MODEL_NOT_SUPPORT`（签名保留） |

## 8. 上机自测

服务进程 `dcas_service_lite` 由产品的 init cfg 配置启动（见 §5）；没有该配置时需要手动启动。
服务运行后使用：

```sh
mms_client_test check    <modelName>   # 检查更新(HTTPS)
mms_client_test info     <modelName>   # 查询已安装信息
mms_client_test download <modelName>   # HTTPS 下载（自动注册状态回调）
mms_client_test pause    <modelName>
mms_client_test resume   <modelName>
mms_client_test cancel   <modelName>
mms_client_test monitor  <modelName>   # 注册回调并等待状态推送
```

> 注：`DownloadByAuth`/`DownloadByCaller` 及 PLUGIN/HOTA 路径在 liteos_a 上调用会得到
> `E_MODEL_NOT_SUPPORT`，请使用 `download`（HTTPS）。

## 9. 测试

liteos_a 测试分两层。

### 9.1 编译机 host 单元测试（无需设备/QEMU）

下载/更新判断的核心算法 `model_version_utils`（解析、取最新版本、同 major 是否
有更新）是无系统依赖的纯 C++，可直接用主机 g++ 编译运行：

```sh
bash foundation/distributeddatamgr/model_manager_service/lite_adapter/test/host/run_host_tests.sh
```

脚本编译 `lite_adapter/test/host/mms_version_utils_host_test.cpp` 与共享的
`model_version_utils.cpp`，输出每条断言结果并以退出码表示通过与否
（0 = 全部通过）。当前覆盖 26 项检查（测试程序输出 `checks=26 failures=0`，脚本随后打印
`[TEST OK]`）：版本解析（大小写 v、短格式、下划线、非法输入）、规范化/目录格式、最高版本选择、
同 major 更新判定等。

新增可在 host 验证的纯逻辑时，在该脚本的 `build_and_run` 列表中追加即可。

### 9.2 设备端集成测试（ARM，需真机/QEMU）

`mms_client_test`（见 §8）是随产品构建的 ARM 可执行，链接与应用相同的
`libmms_client.so`，经 samgr_lite/ipc_single 与 `dcas_service_lite` 跨进程交互，
用于在板级验证：CheckUpdate → 注册状态回调 → HTTPS Download → 进度/状态推送 →
Pause/Resume/Cancel → GetInstallInfo 的端到端闭环。

