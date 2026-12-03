#!/bin/sh
set -eu
project=${1:-.}
build=$(mktemp -d /tmp/streamfab-x11-flush-test.XXXXXX)
trap 'rm -rf "$build"' EXIT HUP INT TERM
for bits in 64 32; do
    cc -m"$bits" -shared -fPIC -O2 -Wall -Wextra -Werror \
        "$project/rootfs/x11-flush.c" -o "$build/flush-$bits.so" -ldl -pthread
    cc -m"$bits" -shared -fPIC -O2 -Wall -Wextra -Werror \
        "$project/tests/x11-flush-fake.c" -o "$build/libfake-$bits.so"
    cc -m"$bits" -Wall -Wextra -Werror "$project/tests/x11-flush-main.c" \
        -L"$build" -Wl,-rpath,"$build" -l:libfake-$bits.so -o "$build/test-$bits"
    LD_PRELOAD="$build/flush-$bits.so" "$build/test-$bits"
    echo "$bits-bit flush callback, recursion guard, existing handler and failed-open tests passed"
done
