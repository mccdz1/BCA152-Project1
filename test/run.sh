#!/bin/sh
# Native tests use the same C functions as the ESP32. No network or device needed.
set -eu
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/plant-tests.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
compiler=${CC:-cc}
"$compiler" --version | head -n 1
set -- -std=c11 -Wall -Wextra -Werror -pedantic
echo "C flags: $*"
"$compiler" "$@" -Icomponents/monitoring/include \
    components/monitoring/monitoring.c test/test_monitoring.c -lm -o "$out/monitoring"
"$out/monitoring"
"$compiler" "$@" -Icomponents/notifications/include \
    components/notifications/encoding.c test/test_encoding.c -o "$out/encoding"
"$out/encoding"
"$compiler" "$@" -Icomponents/notifications/include -Icomponents/monitoring/include \
    components/monitoring/monitoring.c components/notifications/encoding.c \
    test/test_replay.c -lm -o "$out/replay"
"$out/replay"
