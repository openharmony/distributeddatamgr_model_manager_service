#!/bin/bash
#
# Host-side unit tests for the L1 (liteos_a) model manager.
#
# These tests exercise the pure-C++ business logic shared between L1 and L2
# (model version parse/compare/update decision) directly on the build
# machine with the host g++ toolchain - no device or QEMU is required.
#
# Usage:
#   bash lite/test/host/run_host_tests.sh
#
# Exit code: 0 when all checks pass, non-zero otherwise.

set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# lite/test/host -> lite -> component root
MMS_ROOT="$(cd "${SCRIPT_DIR}/../../../" && pwd)"
# component root -> repository code root
REPO_ROOT="$(cd "${MMS_ROOT}/../../../../" && pwd)"

BUILD_DIR="${MMS_ROOT}/lite/test/host/out"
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
    "${MMS_ROOT}/lite/test/host/mms_version_utils_host_test.cpp" \
    "${MMS_ROOT}/framework/native/model_utils/src/model_version_utils.cpp"

echo "============================================================"
if [ "${rc}" -eq 0 ]; then
    echo -e "${GREEN}All L1 host unit tests passed.${NC}"
else
    echo -e "${RED}Some L1 host unit tests failed.${NC}"
fi
exit "${rc}"
