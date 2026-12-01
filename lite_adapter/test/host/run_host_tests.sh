#!/bin/bash
#
# Copyright (c) 2026 Huawei Device Co., Ltd.
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# Host-side unit tests for the L1 (liteos_a) model manager.
#
# These tests exercise the pure-C++ business logic shared between L1 and L2
# (model version parse/compare/update decision) directly on the build
# machine with the host g++ toolchain - no device or QEMU is required.
#
# Usage:
#   bash lite_adapter/test/host/run_host_tests.sh
#
# Exit code: 0 when all checks pass, non-zero otherwise.

set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# lite_adapter/test/host -> lite -> component root
MMS_ROOT="$(cd "${SCRIPT_DIR}/../../../" && pwd)"
# component root -> repository code root
REPO_ROOT="$(cd "${MMS_ROOT}/../../../../" && pwd)"

BUILD_DIR="${MMS_ROOT}/lite_adapter/test/host/out"
mkdir -p "${BUILD_DIR}"

CXX="${CXX:-g++}"
CXXFLAGS="-std=c++17 -O0 -g -Wall -Wextra"

INCLUDES="-I${MMS_ROOT}/framework/native/model_utils/include"

RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m'

rc=0

build_and_run() {
    local name="$1"
    local test_src="$2"
    shift 2
    local bin="${BUILD_DIR}/${name}"

    echo ">> Building ${name}"
    # shellcheck disable=SC2086
    if ! ${CXX} ${CXXFLAGS} ${INCLUDES} "${test_src}" "$@" -o "${bin}"; then
        echo -e "${RED}[BUILD FAIL]${NC} ${name}"
        rc=1
        return
    fi
    echo ">> Running ${name}"
    if ! "${bin}"; then
        echo -e "${RED}[TEST FAIL]${NC} ${name}"
        rc=1
    else
        echo -e "${GREEN}[TEST OK]${NC} ${name}"
    fi
}

# Pure model-version logic (no OS dependency): the core of the update check.
build_and_run "mms_version_utils_test" \
    "${MMS_ROOT}/lite_adapter/test/host/mms_version_utils_host_test.cpp" \
    "${MMS_ROOT}/framework/native/model_utils/src/model_version_utils.cpp"

echo "============================================================"
if [ "${rc}" -eq 0 ]; then
    echo -e "${GREEN}All L1 host unit tests passed.${NC}"
else
    echo -e "${RED}Some L1 host unit tests failed.${NC}"
fi
exit "${rc}"
