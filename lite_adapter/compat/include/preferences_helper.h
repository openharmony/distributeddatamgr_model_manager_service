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

// Lite (liteos_a) shim for the standard NativePreferences API. It implements
// the subset used by mms PreferenceManager on top of a simple line-based
// file store, so the unchanged preference_manager.cpp compiles and persists
// model status without the full preferences component.

#ifndef MMS_LITE_PREFERENCES_HELPER_H
#define MMS_LITE_PREFERENCES_HELPER_H

#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <vector>

namespace OHOS {
namespace NativePreferences {

constexpr int E_OK = 0;
constexpr int E_ERROR = -1;
constexpr int E_KEY_EMPTY = -2;

// Directory mode for the preference store (owner read/write/execute only).
constexpr mode_t PREFS_DIR_MODE = 0700;

struct Options {
    std::string filePath;
    std::string bundleName;
    std::string dataGroupId;
    bool isGskvSupported = false;

    Options() = default;
    Options(const std::string &path, const std::string &bundle = "", const std::string &group = "",
            bool gskv = false)
        : filePath(path), bundleName(bundle), dataGroupId(group), isGskvSupported(gskv)
    {}
};

// Appends the escaped form of one character ('\n' -> "\\n", '\\' -> "\\\\").
inline void PrefEscapeChar(std::string &out, char c)
{
    if (c == '\\') {
        out += "\\\\";
    } else if (c == '\n') {
        out += "\\n";
    } else {
        out.push_back(c);
    }
}

// Escape a single value line: '\n' -> "\\n", '\\' -> "\\\\".
inline std::string PrefEscape(const std::string &in)
{
    std::string out;
    out.reserve(in.size());
    for (char c : in) {
        PrefEscapeChar(out, c);
    }
    return out;
}

// Appends the unescaped form of the character or pair starting at in[i] and
// returns true when a '\' pair was consumed ('\\'+n -> '\n', '\\'+x -> x).
inline bool PrefUnescapePair(const std::string &in, size_t i, std::string &out)
{
    if (in[i] != '\\' || i + 1 >= in.size()) {
        out.push_back(in[i]);
        return false;
    }
    char n = in[i + 1];
    out.push_back(n == 'n' ? '\n' : n);
    return true;
}

inline std::string PrefUnescape(const std::string &in)
{
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        i += PrefUnescapePair(in, i, out) ? 1 : 0;
    }
    return out;
}

class Preferences {
public:
    explicit Preferences(const Options &options) : path_(options.filePath)
    {
        Load();
    }

    ~Preferences() = default;

    int PutInt(const std::string &key, int value)
    {
        return Put(key, std::to_string(value));
    }

    int GetInt(const std::string &key, int defValue)
    {
        std::string s;
        if (!GetRaw(key, s)) {
            return defValue;
        }
        try {
            return std::stoi(s);
        } catch (...) {
            return defValue;
        }
    }

    int PutLong(const std::string &key, int64_t value)
    {
        return Put(key, std::to_string(value));
    }

    int64_t GetLong(const std::string &key, int64_t defValue)
    {
        std::string s;
        if (!GetRaw(key, s)) {
            return defValue;
        }
        try {
            return std::stoll(s);
        } catch (...) {
            return defValue;
        }
    }

    int PutString(const std::string &key, const std::string &value)
    {
        return Put(key, PrefEscape(value));
    }

    std::string GetString(const std::string &key, const std::string &defValue)
    {
        std::string s;
        if (!GetRaw(key, s)) {
            return defValue;
        }
        return PrefUnescape(s);
    }

    int Delete(const std::string &key)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        data_.erase(key);
        // The mutex is held here, so the file is written through StoreLocked(): Flush() would lock
        // the same mutex a second time and never return.
        return StoreLocked() ? E_OK : E_ERROR;
    }

    // Same contract as the platform API: an error code, E_OK on success.
    int FlushSync()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return StoreLocked() ? E_OK : E_ERROR;
    }

    int Flush()
    {
        return FlushSync();
    }

private:
    void Load()
    {
        std::ifstream in(path_);
        if (!in.is_open()) {
            return;
        }
        std::string line;
        while (std::getline(in, line)) {
            size_t pos = line.find('=');
            if (pos == std::string::npos) {
                continue;
            }
            data_[line.substr(0, pos)] = line.substr(pos + 1);
        }
    }

    bool GetRaw(const std::string &key, std::string &out)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = data_.find(key);
        if (it == data_.end()) {
            return false;
        }
        out = it->second;
        return true;
    }

    int Put(const std::string &key, const std::string &value)
    {
        if (key.empty()) {
            return E_KEY_EMPTY;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            data_[key] = value;
        }
        return Flush();
    }

    bool StoreLocked()
    {
        size_t slash = path_.find_last_of('/');
        if (slash != std::string::npos && slash > 0) {
            MkdirAll(path_.substr(0, slash));
        }
        std::ofstream out(path_, std::ios::trunc);
        if (!out.is_open()) {
            return false;
        }
        for (const auto &kv : data_) {
            out << kv.first << "=" << kv.second << "\n";
        }
        out.flush();
        return out.good();
    }

    static void MkdirAll(const std::string &dir)
    {
        std::string cur;
        for (size_t i = 0; i < dir.size(); ++i) {
            cur.push_back(dir[i]);
            if (dir[i] == '/' && cur.size() > 1) {
                mkdir(cur.c_str(), PREFS_DIR_MODE);
            }
        }
        mkdir(dir.c_str(), PREFS_DIR_MODE);
    }

    std::string path_;
    std::map<std::string, std::string> data_;
    std::mutex mutex_;
};

class PreferencesHelper {
public:
    static std::shared_ptr<Preferences> GetPreferences(const Options &options, int &errCode)
    {
        auto pref = std::make_shared<Preferences>(options);
        errCode = E_OK;
        return pref;
    }

    static int RemovePreferencesFromCache(const std::string & /*path*/)
    {
        return E_OK;
    }
};

} // namespace NativePreferences
} // namespace OHOS

#endif // MMS_LITE_PREFERENCES_HELPER_H
