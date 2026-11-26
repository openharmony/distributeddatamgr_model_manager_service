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

// Host-side unit tests for the shared model version logic used by the L1
// download/update flow. Built and run on the build machine (no device/QEMU
// needed) because model_version_utils is pure C++ with no OS dependency.
//
// A tiny self-contained assertion framework is used instead of gtest so the
// test stays independent of the standard-system test stack.

#include <cstdio>
#include <string>
#include <vector>

#include "model_version_utils.h"

using OHOS::ModelManagerService::GetLatestVersion;
using OHOS::ModelManagerService::GetLatestVersionForMajor;
using OHOS::ModelManagerService::FormatModelVersion;
using OHOS::ModelManagerService::FormatModelVersionDir;
using OHOS::ModelManagerService::IsSameMajorUpdate;
using OHOS::ModelManagerService::ModelVersion;
using OHOS::ModelManagerService::ParseModelVersion;

namespace {
int g_failures = 0;
int g_checks = 0;

void Check(bool cond, const std::string &what)
{
    ++g_checks;
    if (cond) {
        printf("[ PASS ] %s\n", what.c_str());
    } else {
        ++g_failures;
        printf("[ FAIL ] %s\n", what.c_str());
    }
}

void EqInt(int64_t actual, int64_t expected, const std::string &what)
{
    if (actual != expected) {
        ++g_failures;
        printf("[ FAIL ] %s (actual=%lld expected=%lld)\n", what.c_str(),
               static_cast<long long>(actual), static_cast<long long>(expected));
    } else {
        ++g_checks;
        printf("[ PASS ] %s (=%lld)\n", what.c_str(), static_cast<long long>(actual));
    }
}

void EqStr(const std::string &actual, const std::string &expected, const std::string &what)
{
    if (actual != expected) {
        ++g_failures;
        printf("[ FAIL ] %s (actual='%s' expected='%s')\n", what.c_str(), actual.c_str(),
               expected.c_str());
    } else {
        ++g_checks;
        printf("[ PASS ] %s ('%s')\n", what.c_str(), actual.c_str());
    }
}

void TestParse()
{
    constexpr int64_t canonicalMinor = 2; // "v1.2.3"
    constexpr int64_t canonicalPatch = 3; // "v1.2.3"
    ModelVersion v = ParseModelVersion("v1.2.3");
    Check(v.valid, "parse v1.2.3 valid");
    EqInt(v.major, 1, "parse major");
    EqInt(v.minor, canonicalMinor, "parse minor");
    EqInt(v.patch, canonicalPatch, "parse patch");

    constexpr int64_t upperMajor = 10; // "V10.20.30"
    constexpr int64_t upperMinor = 20;
    constexpr int64_t upperPatch = 30;
    ModelVersion upper = ParseModelVersion("V10.20.30");
    Check(upper.valid, "uppercase V and two digits");
    EqInt(upper.major, upperMajor, "uppercase major");
    EqInt(upper.minor, upperMinor, "uppercase minor");
    EqInt(upper.patch, upperPatch, "uppercase patch");

    constexpr int64_t shortMajor = 2; // "v2.5"
    constexpr int64_t shortMinor = 5;
    ModelVersion shortVer = ParseModelVersion("v2.5");
    Check(shortVer.valid && shortVer.major == shortMajor && shortVer.minor == shortMinor &&
              shortVer.patch == 0,
          "short v2.5 defaults patch to 0");

    constexpr int64_t legacyMinor = 2; // "v1_2_0"
    ModelVersion underscore = ParseModelVersion("v1_2_0");
    Check(underscore.valid && underscore.major == 1 && underscore.minor == legacyMinor,
          "legacy underscore spelling parses");

    ModelVersion invalid1 = ParseModelVersion("");
    Check(!invalid1.valid, "empty string invalid");

    ModelVersion invalid2 = ParseModelVersion("abc");
    Check(!invalid2.valid, "non-version string invalid");

    ModelVersion uninstalled = ParseModelVersion("v0.0.0");
    Check(uninstalled.valid && uninstalled.major == 0, "v0.0.0 parses as not-installed marker");
}

void TestFormat()
{
    constexpr int64_t minorTwo = 2;
    constexpr int64_t patchThree = 3;
    constexpr int64_t minorFive = 5;
    EqStr(FormatModelVersion(1, minorTwo, patchThree), "v1.2.3", "format canonical");
    EqStr(FormatModelVersion(minorTwo, minorFive), "v2.5.0", "format defaults patch");
    EqStr(FormatModelVersionDir(1, minorTwo, 0), "v1_2_0", "format install dir spelling");
}

void TestGetLatest()
{
    constexpr int64_t latestMajor = 2; // "v2.0.0" wins over v1.x
    std::vector<std::string> versions = { "v1.0.0", "v1.5.0", "v1.5.2", "v2.0.0" };
    ModelVersion latest = GetLatestVersion(versions);
    Check(latest.valid && latest.major == latestMajor && latest.minor == 0, "latest picks highest major");

    constexpr int64_t majorThree = 3; // same-major family
    constexpr int64_t minorFour = 4; // "v3.4.0" wins within major 3
    std::vector<std::string> sameMajor = { "v3.1.0", "v3.4.0", "v3.2.9" };
    ModelVersion latestMinor = GetLatestVersion(sameMajor);
    Check(latestMinor.valid && latestMinor.major == majorThree && latestMinor.minor == minorFour,
          "latest within major picks highest minor");

    ModelVersion empty = GetLatestVersion({});
    Check(!empty.valid, "latest of empty list invalid");

    ModelVersion forMajor = GetLatestVersionForMajor(sameMajor, majorThree);
    Check(forMajor.valid && forMajor.minor == minorFour, "latest-for-major hit");
    constexpr int64_t missingMajor = 9;
    ModelVersion wrongMajor = GetLatestVersionForMajor(sameMajor, missingMajor);
    Check(!wrongMajor.valid, "latest-for-missing-major invalid");
}

void TestUpdateDecision()
{
    // Installed v1.2.0 and a newer same-major minor is published -> update.
    ModelVersion installed = ParseModelVersion("v1.2.0");
    std::vector<std::string> newer = { "v1.3.0", "v2.0.0" };
    Check(IsSameMajorUpdate(installed, newer), "newer same-major triggers minor update");

    std::vector<std::string> older = { "v1.0.0", "v1.1.0" };
    Check(!IsSameMajorUpdate(installed, older), "no update when only older minors exist");

    std::vector<std::string> otherMajorOnly = { "v2.0.0" };
    Check(!IsSameMajorUpdate(installed, otherMajorOnly),
          "a different major alone is not a same-major minor update");

    std::vector<std::string> equalOnly = { "v1.2.0" };
    Check(!IsSameMajorUpdate(installed, equalOnly), "equal version is not an update");

    std::vector<std::string> none = {};
    Check(!IsSameMajorUpdate(installed, none), "empty list never updates");
}
} // namespace

int main()
{
    printf("===== L1 model manager host unit tests (model_version_utils) =====\n");
    TestParse();
    TestFormat();
    TestGetLatest();
    TestUpdateDecision();
    printf("==================================================================\n");
    printf("checks=%d failures=%d\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
