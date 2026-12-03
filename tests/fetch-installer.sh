#!/bin/sh
# Run inside the online image with --network none and --entrypoint sh.
set -eu
test_root=$(mktemp -d)
trap 'rm -rf "$test_root"' EXIT HUP INT TERM
mkdir "$test_root/bin"
cat > "$test_root/bin/wget" <<'STUB'
#!/bin/sh
while [ "$#" -gt 0 ]; do
    case "$1" in -O) destination=$2; shift 2 ;; *) shift ;; esac
done
printf 'request\n' >> "$FETCH_TEST_REQUESTS"
case "$FETCH_TEST_MODE" in
    failure) exit 8 ;;
    invalid) printf '<html>Unavailable</html>' > "$destination" ;;
    success) printf 'MZcurrent-installer' > "$destination" ;;
esac
STUB
chmod +x "$test_root/bin/wget"
export PATH="$test_root/bin:$PATH"
export FETCH_TEST_REQUESTS="$test_root/requests"
destination="$test_root/installer.exe"
printf 'previous-installer' > "$destination"
for FETCH_TEST_MODE in failure invalid; do
    export FETCH_TEST_MODE
    if /usr/local/bin/streamfab-fetch-installer "$destination"; then
        echo 'Bad download unexpectedly accepted.' >&2
        exit 1
    fi
    [ "$(cat "$destination")" = previous-installer ]
done
export FETCH_TEST_MODE=success
/usr/local/bin/streamfab-fetch-installer "$destination"
[ "$(cat "$destination")" = MZcurrent-installer ]
printf 'stale-installer' > "$destination"
/usr/local/bin/streamfab-fetch-installer "$destination"
[ "$(cat "$destination")" = MZcurrent-installer ]
[ "$(wc -l < "$FETCH_TEST_REQUESTS")" -eq 4 ]
sha256sum -c "${destination}.sha256"
test -s "${destination}.source-url"
test -s "${destination}.downloaded-at"
test -z "$(find "$test_root" -name '*.partial.*' -print)"
echo 'PASS: failures rejected, prior file preserved, every fetch refreshed, audit files valid.'
