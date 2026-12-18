#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmpdir=$(mktemp -d "${TMPDIR:-/tmp}/dji-remote-tests.XXXXXX")
trap 'rm -rf "$tmpdir"' EXIT

jobs=""

start_job() {
    name=$1
    shift
    log="$tmpdir/$name.log"
    ( "$@" ) >"$log" 2>&1 &
    jobs="$jobs $name:$!"
}

run_c_test() {
    bin="$tmpdir/test_$1"
    shift
    ${CC:-clang} "$@" -o "$bin"
    "$bin"
}

# Start the longest-running Node UI suite first so it overlaps with C compilation and runs.
start_job phone_ui node --test tests/test_phone_ui.mjs
start_job phone_client node --test tests/test_phone_client.mjs
start_job inspect_mp4 python3 -m unittest discover -s tests -p test_inspect_mp4.py
start_job archive_pipeline python3 -m unittest discover -s tests -p test_archive_pipeline.py

start_job dual_control run_c_test dual_control \
    -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -I main/headless tests/test_dual_control.c main/headless/dual_control.c
start_job capture run_c_test capture \
    -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -I main/headless tests/test_capture.c main/headless/capture.c
start_job phone_wire run_c_test phone_wire \
    -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined \
    -I main/headless tests/test_phone_wire.c main/headless/phone_wire.c

# Set CJSON_CFLAGS/CJSON_LIBS for a non-system cJSON installation.
# Darwin hides mkdtemp in strict POSIX mode unless its extension set is enabled.
case "$(uname -s)" in Darwin) host_cflags=-D_DARWIN_C_SOURCE ;; *) host_cflags= ;; esac
for test in journal control_service phone_service camera_selection; do
    sources="main/headless/journal.c"
    if [ "$test" = control_service ] || [ "$test" = phone_service ] || [ "$test" = camera_selection ]; then
        sources="$sources main/headless/capture.c main/headless/control_service.c"
    fi
    if [ "$test" = phone_service ]; then
        sources="$sources main/headless/phone_service.c"
    fi
    start_job "$test" run_c_test "$test" \
        -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined $host_cflags \
        -I main/headless -I tests/stubs ${CJSON_CFLAGS:--I/usr/include/cjson} \
        "tests/test_$test.c" $sources ${CJSON_LIBS:--lcjson} -lm
done

start_job camera_status run_c_test camera_status \
    -std=c11 -Wall -Wextra -Werror -Wno-newline-eof -fsanitize=address,undefined \
    -I tests/stubs -I main -I ble -I logic -I protocol \
    tests/test_camera_status.c logic/status_logic.c logic/enums_logic.c

failed=0
for entry in $jobs; do
    name=${entry%:*}
    pid=${entry#*:}
    rc=0
    wait "$pid" || rc=$?
    if [ "$rc" -ne 0 ]; then
        printf 'FAIL: %s (exit %d)\n' "$name" "$rc" >&2
        cat "$tmpdir/$name.log" >&2
        failed=1
    else
        printf 'PASS: %s\n' "$name"
    fi
done
if [ "$failed" -ne 0 ]; then
    exit 1
fi

sh tests/run_handshake_tests.sh
