# liteos_a（小系统）模型管理适配 — 修改方案与测试指引

> 用途：当前环境无 liteos_a 真机/QEMU，无法运行端到端用例。本文供在**标准系统（L2）**
> 上先做回归验证，确认本次 liteos_a 适配对 L2 零影响；并给出 liteos_a 侧的构建/测试方法供后续上机。

## 0. 一句话背景

为模型管理新增 **liteos_a（small system）** 形态支持，复用 L2 同一份云端
HTTPS 下载/更新业务核心，新增的代码全部隔离在 `lite_adapter/` 目录；对现有文件只加
`if (defined(ohos_lite))` 形态守卫，**不改 L2 业务逻辑**。

全部 liteos_a 适配代码都在本仓 `foundation/distributeddatamgr/model_manager_service` 的
`lite_adapter/` 目录下。下载适配器（libcurl + mbedtls）的源码也在本仓
`framework/native/model_download_adapter/`，liteos_a 直接把它编译进 `libmms_lite_core.a`，
不依赖独立的适配器仓库，运行时也不加载适配器动态库。

> **板级产品配置**在 vendor 仓（见 §3.1），L2 回归不依赖它。

---

## 1. 修改方案概述

### 1.1 形态隔离开关

- liteos_a/liteos_m 构建会定义 `ohos_lite=true`（`build/lite/ohos_var.gni`）；
  L2 无此变量。
- 所有既有 `BUILD.gn` 统一改成：
  ```gn
  if (defined(ohos_lite)) {
    group("<同名target>") {}        # liteos_a: 空 group 占位，保持 bundle label 可解析
  } else {
    ohos_shared_library/ohos_unittest/idl ...   # L2: 原有内容原样保留
  }
  ```
- liteos_a 真实实现放在新增的 `lite_adapter/BUILD.gn`，自身也做形态守卫，L2 下解析为空 group。

### 1.2 liteos_a 新增代码结构（仅在 model_manager_service 仓）

```
lite_adapter/
├── BUILD.gn                 # liteos_a target：core/client/service/test/云配置
├── README.md                # 详细架构文档（优先阅读）
├── compat/include/          # 同名头垫片：顶替 liteos_a 缺失的标准系统库
│   ├── parcel.h refbase.h iremote_*.h ipc_skeleton.h
│   ├── ffrt.h preferences_helper.h hilog/log.h errors.h parameters.h
│   ├── openssl/sha.h （-> mbedtls） ...
├── port/                    # 平台能力替换实现（与 L2 同函数签名）
│   ├── mms_ffrt_lite.cpp            # FFRT -> std::thread
│   ├── mms_sha256_lite.cpp          # OpenSSL -> mbedtls
│   ├── common_utils_lite.cpp        # Wi-Fi SDK 查连接状态（wifi_sdk）
│   ├── mms_wifi_event_lite.cpp      # wifi_sdk RegisterCallBack 连接事件
│   ├── mms_event_subscriber_lite.cpp
│   ├── mms_auth_lite.cpp            # 无鉴权弹窗，HTTPS 直接放行
│   ├── model_xml_parser_lite.cpp    # libxml2 桩（云模型走 JSON）
│   ├── http_download_adapter_lite.cpp   # HTTPS 下载校验服务器证书用的 CA 证书包路径
│   └── file_utils_disk_space_lite.cpp   # 安装前的空间检查：按包内容计算所需空间
├── ipc/                     # ipc_single C IPC 编解码/回调注册表
├── service/                 # samgr_lite 服务进程 dcas_service_lite
├── client/                  # 实现 mms_client.h 同签名 + mms_client_test
├── docs/                    # 适配说明与测试指引（本文档）
└── test/host/               # 可在编译机直接跑的纯逻辑单测
```

### 1.3 liteos_a 与 L2 能力差异（预期内的裁剪）

| 能力 | L2 | liteos_a |
|---|---|---|
| HTTPS 云端下载/更新/暂停/恢复/取消/状态回调 | ✅ | ✅（完整保留） |
| IPC | C++ Binder(IDL) | samgr_lite + ipc_single（C） |
| 进程模型 | sa_main 宿主 .so | 独立可执行 `dcas_service_lite` |
| 加密 / HTTP / 解压 / JSON | openssl/curl/zlib/cjson | mbedtls/curl(mbedtls)/内置minizip/cjson |
| 并发 | FFRT | std::thread（ffrt.h 垫片） |
| 持久化 | NativePreferences | 文件 KV（preferences_helper.h 垫片） |
| 系统参数 | sysparam | **真实依赖 libbegetutil**（C API 包装） |
| Wi-Fi 状态/事件 | wifi SDK | **真实依赖 wifi:wifi_sdk**（RegisterCallBack） |
| 下载适配器 | 内置 HTTPS 适配器（`framework/native/model_download_adapter/`，编入 `mms_utils`） | 同一份源码，编入 `libmms_lite_core.a` |
| 安装前的空间检查 | 固定规则：所需空间 = 2 × 模型大小上限 + 500 MB 预留 − 已下载部分 | 按包内容计算：ZIP 包各条目解压后大小之和 + 1 MB 余量，空闲空间不小于该值就安装（`lite_adapter/port/file_utils_disk_space_lite.cpp`） |
| PLUGIN / CLOUD_ROM(HOTA) | 内置适配器未实现：`CheckModelInfo`/`RegisterAutoUpgrade`/`Install` 返回 `E_MODEL_NOT_SUPPORT` | 同 L2；配置层也不产出这两类模型 |
| DownloadByAuth / DownloadByCaller | ✅ | ❌ 返回 E_MODEL_NOT_SUPPORT（方法签名保留） |
| 多用户 / 鉴权弹窗 | ✅ | userId 恒 0 / 放行 |

> 关键：liteos_a 没有任何硬编码 IP/端口；联网与事件都走真实 `wifi_sdk`，系统参数走真实
> `libbegetutil`。

---

## 2. 在 L2（标准系统）上的回归测试【本次重点】

目标：证明新增 liteos_a 适配**没有改变 L2 的编译产物与行为**。所有验证都在标准产品
（如本树的 `wukong100`）进行。

### 2.1 编译回归（必做）

在 OpenHarmony 源码根目录执行：

```bash
# (1) 组件整体聚合 target（L2 走 else 分支，含 service/client/idl/云配置）
./build.sh --product-name wukong100 -ccache --build-target model_manager_service

# (2) 客户端库
./build.sh --product-name wukong100 -ccache --build-target mms_client

# (3) 工具库（内置下载适配器随该库一起编译，产物 libmms_utils.z.so）
./build.sh --product-name wukong100 -ccache --build-target mms_utils
```

**预期**：全部 `build success`。
**判定要点（证明 L2 走的是原实现）**：
- 产物仍为标准形态：
  - `out/wukong100/.../libmms_service.z.so`
  - `out/wukong100/.../libmms_client.z.so`
  - `libmms_utils.z.so`
- **不应**出现 `dcas_service_lite`、`libmms_lite_core.a`、`libmms_client.so`(lite) 等 liteos_a 产物；
- `lite_adapter/` 目录下任何 `.cpp` 都不应被 L2 编译（可查 ninja，见下）。

```bash
# 反向核查：L2 编译不得触碰 lite 源 / 不得带 lite_adapter/compat 头路径
find out/wukong100 -path "*model_manager_service*" -name "*.o" | grep -E "/lite_adapter/|_lite\.o"   # 期望：无输出
grep -r -n "lite_adapter/compat" out/wukong100/obj/foundation/distributeddatamgr/model_manager_service 2>/dev/null  # 期望：无输出
```

### 2.2 单元测试回归（必做）

L2 已有完整的 gtest 套件，被测的业务源码与 liteos_a 共用同一份。构建并运行：

```bash
# model_manager 模块单测
./build.sh --product-name wukong100 -ccache \
  --build-target MMSSha256HasherTest FileUtilTest MmsScheduledTimerTest \
  PreferenceManagerTest MMSModelStatusManagerTest MmsModelConfigManagerTest \
  LocalModelConfigManagerTest MmsModelXmlParserTest MmsEventSubscriberTest \
  MmsFfrtTest MmsZipExtractorTest ModelDownloadManagerTest \
  ModelDownloadManagerMockTest ModelFileManagerTest ModelFileManagerMockTest \
  ServiceCallbackManagerTest ModelAuthManagerTest

# 云端配置管理单测（部件特性 model_manager_service_enable_cloud_config 开启时）
./build.sh --product-name wukong100 -ccache --build-target CloudConfigManagerTest

# 内置下载适配器单测
./build.sh --product-name wukong100 -ccache --build-target HttpDownloadAdapterTest

# client SDK 单测
./build.sh --product-name wukong100 -ccache \
  --build-target MmsSdkMockTest MMSManagerTest MmsModelStatusCallbackTest MmsSdkTest
```

或直接用部件的测试聚合 target（构建系统按 `bundle.json` 的 `test` 段生成
`model_manager_service_test`，包含下列五项）：
- `test/unittest/model_manager:unittest`
- `test/unittest/model_download_adapter:unittest`
- `test/unittest/client:unittest`
- `test/fuzztest:fuzztest`
- `test/demo:demo`

```bash
./build.sh --product-name wukong100 -ccache --build-target model_manager_service_test
```

上机/标准系统运行测试二进制（部署到设备后执行，产物在
`out/wukong100/tests/unittest/model_manager_service/deployment/`），所有用例应 PASS。重点关注与本次隔离边界相关：
`MmsFfrtTest`、`PreferenceManagerTest`、`MMSSha256HasherTest`、
`MmsEventSubscriberTest`、`ModelAuthManagerTest`、`ModelFileManagerTest`。

### 2.3 host 侧纯逻辑单测（liteos_a/L2 共享代码，编译机可直接跑）

版本解析/比较是下载更新判断的核心，纯 C++ 无系统依赖，新增了不依赖设备的 host 测试：

```bash
bash foundation/distributeddatamgr/model_manager_service/lite_adapter/test/host/run_host_tests.sh
```
**预期**：`checks=26 failures=0`，退出码 0。

### 2.4 静态检查：确认 lite 专用代码只在 `lite_adapter/` 下

```bash
cd foundation/distributeddatamgr/model_manager_service
# 提到 ohos_lite 的非 lite 文件：期望只有各目录下的 BUILD.gn（形态守卫）
git grep -l ohos_lite -- . ':!lite_adapter'
```
预期：垫片头、平台替换实现、IPC、服务端和客户端的 lite 实现全部在 `lite_adapter/` 下；
其余目录只在 `BUILD.gn` 中用 `if (defined(ohos_lite))` 做形态守卫，L2 的业务源码不引用
`lite_adapter/compat` 下的头文件。

---

## 3. liteos_a 构建与测试方法（供后续小系统设备/QEMU）

### 3.1 产品配置（板级，vendor 仓）

以小系统产品 `ipcamera_hispark_taurus_linux` 为例，板级配置在 vendor 仓的
`vendor/hisilicon/hispark_taurus_linux/config.json`：
- `communication` 子系统启用部件 `"wifi"`（提供 Wi-Fi SDK）；
- `distributeddatamgr` 子系统增加部件 `"model_manager_service"`（下载适配器已在该部件内，
  不需要其它部件）。

产品还需要在 init cfg 中增加 `dcas_service_lite` 的服务条目（`start dcas_service_lite`），
服务才会随系统启动；没有该条目时需要手动启动这个可执行文件。

### 3.2 编译

```bash
# 组件（服务、客户端、自测程序、云配置）
./build.sh --product-name ipcamera_hispark_taurus_linux --build-target mms_lite
# 完整镜像
./build.sh --product-name ipcamera_hispark_taurus_linux
```

产物位于输出目录 `out/hispark_taurus/ipcamera_hispark_taurus_linux/`：`bin/dcas_service_lite`、
`bin/mms_client_test`、`libmms_client.so`（输出目录根目录）和
`system/etc/cloud_config/mms_cloud_server.json`（target `mms_lite_cloud_config`）和
`system/etc/ssl/certs/cacert.pem`（target `mms_lite_ca_bundle`）。
镜像中的位置由产品 `fs.yml` 的目录映射决定（`bin`→`/bin`、`usr/lib`→`/usr/lib`、`system`→`/system`），
输出目录根目录下的 `.so` 由打包脚本 `build/ohos/packages/fs_process.py` 在生成镜像前移入 `usr/lib`：

| 设备路径 | 内容 |
|---|---|
| `/bin/dcas_service_lite` | 服务进程（由 init 配置启动，见 §3.1） |
| `/bin/mms_client_test` | 命令行自测程序 |
| `/usr/lib/libmms_client.so` | 客户端 SDK |
| `/system/etc/cloud_config/mms_cloud_server.json` | 云端描述符 |
| `/system/etc/ssl/certs/cacert.pem` | HTTPS 下载校验服务器证书用的 CA 根证书包 |

本次适配只做了目标级构建（上面的第一条命令），没有生成完整 rootfs；"设备路径"一列按 `fs.yml`
的映射列出，上机时以完整镜像（第二条命令）的实际布局为准。

依赖库应齐备：libwifi_sdk.so、libbegetutil.so、libcurl_shared.so、libmbedtls.so、
libcjson_shared.so、libzlib_shared.so、libipc_single.so、libsamgr.so。

### 3.3 端到端用例（上机）

设备启动后 init 自动拉起服务，用自测程序跨进程验证：
```sh
mms_client_test check    <modelName>   # 检查更新（走云端 HTTPS）
mms_client_test info     <modelName>   # 查询已安装信息
mms_client_test download <modelName>   # 下载（自动注册状态回调）
mms_client_test pause    <modelName>
mms_client_test resume   <modelName>
mms_client_test cancel   <modelName>
mms_client_test monitor  <modelName>   # 注册回调并等待状态推送
```
关注点：状态回调能收到下载进度/完成事件；SHA256 校验、zip 解压落盘、旧版本清理。
PLUGIN/HOTA/鉴权接口在 liteos_a 调用应返回不支持（`E_MODEL_NOT_SUPPORT`）。

---

## 4. 改动范围（便于 Review）

**model_manager_service 仓**
- 形态守卫/聚合 target：根 `BUILD.gn`、`bundle.json`（`adapted_system_type` 含 "small"、
  sub_component 含 `lite_adapter:mms_lite`）、`services/utils/client/interfaces/etc/test`
  下各 `BUILD.gn`。
- lite 专用代码：整个 `lite_adapter/` 目录（compat / port / ipc / service / client / test/host / docs）。
- 下载适配器：`framework/native/model_download_adapter/`（liteos_a 与 L2 共用同一份源码）。

**vendor 板级集成（vendor 仓，按产品配置）**
- `vendor/hisilicon/hispark_taurus_linux/config.json`；init cfg 中的服务条目见 §3.1。

## 5. 验收标准小结

1. L2：`model_manager_service` / `mms_client` 构建成功，既有全部单测 PASS，
   且 L2 不编译任何 `lite_adapter/` 源、不带 `lite_adapter/compat` 头；lite 专用代码只在 `lite_adapter/` 下。
2. host：`run_host_tests.sh` 26/26 通过。
3. liteos_a（上机阶段）：产物与依赖库齐备，`mms_client_test download` 端到端通过；
   PLUGIN/HOTA/鉴权接口返回 NOT_SUPPORT。
