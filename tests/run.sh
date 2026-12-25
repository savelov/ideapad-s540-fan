#!/bin/sh
# Compiles the driver source, without its kernel headers, into a test program.
set -e
cd "$(dirname "$0")/.."
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
grep -v '^#include <linux/' s540_fan.c > "$t/driver_body.h"
gcc -std=gnu11 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -I"$t" tests/test_driver.c -o "$t/test"
"$t/test" "$@"
