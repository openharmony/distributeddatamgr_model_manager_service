/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.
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

#ifndef MMS_CJSON_MOCK_H
#define MMS_CJSON_MOCK_H

// cJSON 链接替身（link double）：覆盖 cJSON_CreateArray / cJSON_AddItemToObjectCS /
// cJSON_AddStringToObject / cJSON_AddBoolToObject 四个符号，正常路径与 libcjson 行为等价
// （节点按 cJSON.h 布局 calloc 构造，与真实库默认 malloc/free hooks 兼容，可被真实
// cJSON_Delete / cJSON_PrintUnformatted 正常处理）；失败开关仅按测试意图定向返回失败，
// 用于覆盖 model_config_manager.cpp 落盘链路的 cJSON 失败臂（run7 D 类 9 处）。
// 其余 cJSON 符号不覆写，仍由 libcjson.so 提供。
extern "C" {
// 非 0 时 cJSON_CreateArray 返回 nullptr（覆盖 850 首臂 !array）
extern bool g_cjsonMockCreateArrayFail;
// 非 nullptr 且 key 精确匹配时 cJSON_AddItemToObjectCS 返回 false（覆盖 850 次臂/852-855/874/883）
extern const char *g_cjsonMockAddItemCSFailKey;
// 非 nullptr 且 name 精确匹配时 cJSON_AddStringToObject 返回 nullptr（覆盖 909）
extern const char *g_cjsonMockAddStringFailKey;
// 非 nullptr 且 name 精确匹配时 cJSON_AddBoolToObject 返回 nullptr（覆盖 910）
extern const char *g_cjsonMockAddBoolFailKey;
}

// 复位全部失败开关：每个用例进入/退出时必须调用，防止失败注入跨用例泄漏
void CjsonMockReset();

#endif  // MMS_CJSON_MOCK_H
