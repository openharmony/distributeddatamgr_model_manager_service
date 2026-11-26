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

// Lite (liteos_a) compatibility shim for the standard HiLog API used by mms.
// hilog_lite does not provide HILOG_IMPL; route to printf and normalize
// HiLog placeholders such as %{public}s / %{private}d to plain %s / %d.

#ifndef MMS_LITE_HILOG_SHIM_H
#define MMS_LITE_HILOG_SHIM_H

#include <cstdarg>
#include <cstdio>
#include <string>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LOG_DEBUG = 3,
    LOG_INFO = 4,
    LOG_WARN = 5,
    LOG_ERROR = 6,
    LOG_FATAL = 7,
} LogLevel;

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus

#include <string>

inline const char *MmsLiteLevelPrefix(LogLevel level)
{
    switch (level) {
        case LOG_DEBUG: return "D";
        case LOG_INFO:  return "I";
        case LOG_WARN:  return "W";
        case LOG_ERROR: return "E";
        case LOG_FATAL: return "F";
        default:        return "I";
    }
}

// Turns "%{public}s"/"%{private}d" into "%s"/"%d" and drops unknown brace specs.
inline std::string MmsLiteNormalizeFmt(const char *fmt)
{
    std::string out;
    for (const char *p = fmt; p && *p != '\0';) {
        if (*p == '%') {
            const char *q = p + 1;
            // copy any flags/width/precision that printf understands
            while (*q == '-' || *q == '+' || *q == ' ' || *q == '#' || *q == '0' ||
                   (*q >= '0' && *q <= '9') || *q == '.' || *q == '*') {
                q++;
            }
            // Skip a HiLog visibility block {public}/{private} right after '%'.
            if (*q == '{') {
                const char *close = q;
                while (*close != '\0' && *close != '}') {
                    close++;
                }
                if (*close == '}') {
                    out.push_back('%');
                    // Re-emit any length modifier that follows the brace block.
                    const char *r = close + 1;
                    while (*r == 'l' || *r == 'h' || *r == 'z' || *r == 'j' || *r == 't' || *r == 'L') {
                        out.push_back(*r);
                        r++;
                    }
                    out.push_back(*r == '\0' ? 's' : *r);
                    p = (*r == '\0') ? r : r + 1;
                    continue;
                }
            }
            // Ordinary printf specifier: copy through the conversion char.
            out.push_back('%');
            p = q;
            const char *len = p;
            while (*len == 'l' || *len == 'h' || *len == 'z' || *len == 'j' || *len == 't' || *len == 'L') {
                out.push_back(*len);
                len++;
            }
            p = len;
            if (*p != '\0') {
                out.push_back(*p);
                p++;
            }
        } else {
            out.push_back(*p);
            p++;
        }
    }
    return out;
}

inline void MmsLiteLogPrint(LogLevel level, unsigned int domain, const char *tag,
                            const char *fmt, ...)
{
    (void)domain;
    std::string norm = MmsLiteNormalizeFmt(fmt);
    printf("%s [%s] ", MmsLiteLevelPrefix(level), tag ? tag : "mms");
    va_list args;
    va_start(args, fmt);
    vprintf(norm.c_str(), args);
    va_end(args);
    printf("\n");
    fflush(stdout);
}

#endif // __cplusplus

#define LOG_CORE 0
#define HILOG_IMPL(type, level, domain, tag, fmt, ...) \
    MmsLiteLogPrint(level, domain, tag, fmt, ##__VA_ARGS__)

#endif // MMS_LITE_HILOG_SHIM_H
