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

#include "cjson_mock.h"

#include <cstdlib>
#include <cstring>

extern "C" {
#include <cJSON.h>
}

// 与 third_party/cJSON/cJSON.c v1.7.19 逐行对齐的等价实现：
// - 节点分配用 calloc（等价 cJSON_New_Item + memset，默认 hooks 下与 libcjson 分配同源 free 兼容）
// - 键 attach 逻辑移植自静态 add_item_to_object/add_item_to_array/suffix_object
// 未覆写的 cJSON 符号（CreateObject/CreateString/CreateBool/Delete/PrintUnformatted 等）
// 仍由 libcjson.so 提供，与替身节点互通（相同 struct 布局 + 默认 hooks）。

bool g_cjsonMockCreateArrayFail = false;
const char *g_cjsonMockAddItemCSFailKey = nullptr;
const char *g_cjsonMockAddStringFailKey = nullptr;
const char *g_cjsonMockAddBoolFailKey = nullptr;

void CjsonMockReset()
{
    g_cjsonMockCreateArrayFail = false;
    g_cjsonMockAddItemCSFailKey = nullptr;
    g_cjsonMockAddStringFailKey = nullptr;
    g_cjsonMockAddBoolFailKey = nullptr;
}

namespace {
cJSON *MockNewItem()
{
    // 等价 cJSON_New_Item(&global_hooks)：默认 hooks 为 malloc+memset
    return static_cast<cJSON *>(std::calloc(1, sizeof(cJSON)));
}

char *MockStrdup(const char *str)
{
    if (str == nullptr) {
        return nullptr;
    }
    const size_t len = std::strlen(str) + 1;
    char *copy = static_cast<char *>(std::malloc(len));
    if (copy != nullptr) {
        std::memcpy(copy, str, len);
    }
    return copy;
}

void MockSuffixObject(cJSON *prev, cJSON *item)
{
    prev->next = item;
    item->prev = prev;
}

int MockAddItemToArray(cJSON *array, cJSON *item)
{
    if (item == nullptr || array == nullptr || array == item) {
        return 0;
    }
    cJSON *child = array->child;
    if (child == nullptr) {
        array->child = item;
        item->prev = item;
        item->next = nullptr;
        return 1;
    }
    if (child->prev != nullptr) {
        MockSuffixObject(child->prev, item);
        array->child->prev = item;
    }
    return 1;
}

// constant_key=1 对应 cJSON_AddItemToObjectCS（键不复制，置 StringIsConst）；
// constant_key=0 对应 cJSON_AddItemToObject（键 strdup 复制）
int MockAddItemToObjectImpl(cJSON *object, const char *key, cJSON *item, int constantKey)
{
    if (object == nullptr || key == nullptr || item == nullptr || object == item) {
        return 0;
    }
    char *newKey = nullptr;
    int newType = 0;
    if (constantKey != 0) {
        newKey = const_cast<char *>(key);
        newType = item->type | cJSON_StringIsConst;
    } else {
        newKey = MockStrdup(key);
        if (newKey == nullptr) {
            return 0;
        }
        newType = item->type & ~cJSON_StringIsConst;
    }
    if (!(item->type & cJSON_StringIsConst) && item->string != nullptr) {
        std::free(item->string);
    }
    item->string = newKey;
    item->type = newType;
    return MockAddItemToArray(object, item);
}
}  // namespace

extern "C" {

cJSON *cJSON_CreateArray(void)
{
    if (g_cjsonMockCreateArrayFail) {
        return nullptr;
    }
    cJSON *node = MockNewItem();
    if (node != nullptr) {
        node->type = cJSON_Array;
    }
    return node;
}

cJSON_bool cJSON_AddItemToObjectCS(cJSON *object, const char *string, cJSON *item)
{
    if (g_cjsonMockAddItemCSFailKey != nullptr && string != nullptr &&
        std::strcmp(string, g_cjsonMockAddItemCSFailKey) == 0) {
        // 模拟 attach 失败：item 不上链，由调用方负责 Delete（对应 852-855 清理臂）
        return 0;
    }
    return MockAddItemToObjectImpl(object, string, item, 1);
}

cJSON *cJSON_AddStringToObject(cJSON *const object, const char *const name, const char *const string)
{
    if (g_cjsonMockAddStringFailKey != nullptr && name != nullptr &&
        std::strcmp(name, g_cjsonMockAddStringFailKey) == 0) {
        return nullptr;
    }
    // cJSON_CreateString 未覆写，转发真实实现，保证节点与 libcjson 全兼容
    cJSON *stringItem = cJSON_CreateString(string);
    if (stringItem == nullptr) {
        return nullptr;
    }
    if (MockAddItemToObjectImpl(object, name, stringItem, 0) != 0) {
        return stringItem;
    }
    cJSON_Delete(stringItem);
    return nullptr;
}

cJSON *cJSON_AddBoolToObject(cJSON *const object, const char *const name, const cJSON_bool boolean)
{
    if (g_cjsonMockAddBoolFailKey != nullptr && name != nullptr &&
        std::strcmp(name, g_cjsonMockAddBoolFailKey) == 0) {
        return nullptr;
    }
    cJSON *boolItem = cJSON_CreateBool(boolean);
    if (boolItem == nullptr) {
        return nullptr;
    }
    if (MockAddItemToObjectImpl(object, name, boolItem, 0) != 0) {
        return boolItem;
    }
    cJSON_Delete(boolItem);
    return nullptr;
}
}  // extern "C"
