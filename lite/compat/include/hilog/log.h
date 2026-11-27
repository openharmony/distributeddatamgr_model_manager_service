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

// True for printf flag/width/precision characters understood by vprintf.
inline bool MmsLiteIsFlagOrWidthChar(char c)
{
    return c == '-' || c == '+' || c == ' ' || c == '#' || c == '0' ||
        (c >= '0' && c <= '9') || c == '.' || c == '*';
}

// True for C printf length-modifier characters (l, h, z, j, t, L).
inline bool MmsLiteIsLengthModifier(char c)
{
    return c == 'l' || c == 'h' || c == 'z' || c == 'j' || c == 't' || c == 'L';
}

// Copies the run of length modifiers starting at p into out; returns the
// position just past the run.
inline const char *MmsLiteCopyLengthModifier(std::string &out, const char *p)
{
    while (*p != '\0' && MmsLiteIsLengthModifier(*p)) {
        out.push_back(*p);
        p++;
    }
    return p;
}

// Returns the position of the '}' that closes a HiLog visibility block
// starting at q, or nullptr when the block is missing or unterminated.
inline const char *MmsLiteFindCloseBrace(const char *q)
{
    if (*q != '{') {
        return nullptr;
    }
    const char *close = q;
    while (*close != '\0' && *close != '}') {
        close++;
    }
    return (*close == '}') ? close : nullptr;
}

// If a HiLog visibility block {public}/{private} starts at q, re-emits '%',
// the following length modifier and the conversion char into out, advances p
// past the whole specifier and returns true; otherwise out and p stay intact.
inline bool MmsLiteEmitBraceSpec(std::string &out, const char *&p, const char *q)
{
    const char *close = MmsLiteFindCloseBrace(q);
    if (close == nullptr) {
        return false;
    }
    out.push_back('%');
    const char *r = MmsLiteCopyLengthModifier(out, close + 1);
    out.push_back(*r == '\0' ? 's' : *r);
    p = (*r == '\0') ? r : r + 1;
    return true;
}

// Copies an ordinary printf specifier: q points just past '%'; emits '%',
// the length modifier and the conversion char, then advances p.
inline void MmsLiteEmitPlainSpec(std::string &out, const char *&p, const char *q)
{
    out.push_back('%');
    p = MmsLiteCopyLengthModifier(out, q);
    if (*p != '\0') {
        out.push_back(*p);
        p++;
    }
}

// Copies the specifier that starts at p (pointing at '%') into out and
// advances p past it: brace specs are normalized or dropped, anything else
// is copied through as a plain printf specifier.
inline void MmsLiteCopySpecifier(std::string &out, const char *&p)
{
    const char *q = p + 1;
    while (MmsLiteIsFlagOrWidthChar(*q)) {
        q++;
    }
    if (MmsLiteEmitBraceSpec(out, p, q)) {
        return;
    }
    MmsLiteEmitPlainSpec(out, p, q);
}

// Turns "%{public}s"/"%{private}d" into "%s"/"%d" and drops unknown brace specs.
inline std::string MmsLiteNormalizeFmt(const char *fmt)
{
    std::string out;
    for (const char *p = fmt; p != nullptr && *p != '\0';) {
        if (*p != '%') {
            out.push_back(*p++);
            continue;
        }
        MmsLiteCopySpecifier(out, p);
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
