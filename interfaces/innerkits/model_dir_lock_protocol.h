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

#ifndef MMS_INNERKITS_INCLUDE_MODEL_DIR_LOCK_PROTOCOL_H
#define MMS_INNERKITS_INCLUDE_MODEL_DIR_LOCK_PROTOCOL_H

#include <sys/types.h>

namespace OHOS {
namespace ModelManagerService {

// 模型目录共享锁协议常量。
// 本仓库（老化清理 / 主动清理）与运行态仓库（模型加载 / 卸载）在模型安装目录
// （models/<modelName>/<version>/）内对同一把 .lock 文件做 flock 互斥：
// 清理方取排他锁，运行态取共享锁。文件名与权限是本协议的 ABI，任何一侧都不得
// 单独修改，否则两侧将无法再锁住对方的目录，清理保护失效。
//
// Shared lock-protocol constants for the model install directory. Both this
// repository (aging/active cleanup) and the runtime repository (load/unload)
// flock this file inside the model install directory (models/<modelName>/<version>/):
// cleanup takes an exclusive lock while the runtime holds a shared lock. The file
// name and permission are the ABI of this protocol and must not be changed on one
// side only, or the two sides could no longer lock each other's directories.
constexpr const char *MODEL_DIR_LOCK_FILE_NAME = ".lock";
constexpr mode_t MODEL_DIR_LOCK_FILE_PERMISSION = 0644;

} // namespace ModelManagerService
} // namespace OHOS

#endif // MMS_INNERKITS_INCLUDE_MODEL_DIR_LOCK_PROTOCOL_H
