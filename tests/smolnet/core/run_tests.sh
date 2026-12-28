#!/bin/bash
# Host tests for src/smolnet: the pure C parts, then whole page loads
# against servers.py with a stand-in Toolbox (macstub/). It uses its own
# ports, so a server left running for other tests is no trouble.
set -e
cd "$(dirname "$0")"
SRC=../../../src
TLS="$SRC/tls"
OUT="${TMPDIR:-/tmp}/geomys-core-tests"
mkdir -p "$OUT"
# -fsigned-char: like the Mac compiler
CC="${CC:-gcc} -std=gnu99 -g -O1 -fsigned-char"
CC="$CC -fsanitize=address,undefined -fno-sanitize-recover=all"
WARN="-Wall -Wextra"

python3 ../../../scripts/mkhome.py --check
$CC $WARN -o "$OUT/smolnet" test_smolnet.c $SRC/smolnet/smolnet.c
"$OUT/smolnet"

GEMINI=
if [ -f "$TLS/bearssl/src/hash/sha2small.c" ]; then
    # Everything the TLS agent of the tree ships, built once
    BINC="-I$TLS/bearssl/inc -I$TLS/bearssl/src -I$TLS"
    LIB="$OUT/libtls.a"
    if [ ! -f "$LIB" ] || [ -n "$(find $TLS -name '*.[ch]' -newer "$LIB")" ]; then
        rm -rf "$OUT/tls"; mkdir -p "$OUT/tls"
        for f in $(find $TLS -name '*.c'); do
            $CC -w $BINC -c "$f" -o "$OUT/tls/$(basename "$f" .c).o"
        done
        rm -f "$LIB"; ar rcs "$LIB" "$OUT"/tls/*.o
    fi
    GEMINI="-DGEOMYS_GEMINI $BINC $LIB"
    # Pascal strings ("\p...") for a compiler that doesn't know them
    for f in tofu preffile; do
        python3 - "$SRC/smolnet/$f.c" "$OUT/$f.c" <<'PY'
import re, sys
s = open(sys.argv[1]).read()
s = re.sub(r'"\\p([^"]*)"', lambda m: '"\\%03o" "%s"' % (len(m[1]), m[1]), s)
open(sys.argv[2], "w").write(s)
PY
    done
    $CC -w -DSMOL_HOST_TEST $BINC -c $SRC/smolnet/entropy.c -o "$OUT/entropy.o"
    $CC -w -Imacstub -I$SRC/smolnet -I$SRC $BINC -o "$OUT/trust" \
        test_trust.c "$OUT/tofu.c" "$OUT/preffile.c" "$OUT/entropy.o" "$LIB"
    "$OUT/trust"
    $CC $WARN -DSMOL_HOST_TEST -I$TLS -o "$OUT/ident" test_ident.c \
        $SRC/smolnet/ident.c
    "$OUT/ident"
    for i in 0 1 2 3 4 5 6 7 8 9; do "$OUT/trust" $i; done
else
    echo "trust: skipped, no BearSSL in the tree"
fi

$CC -w -Dpascal= -Imacstub -I$SRC -I$SRC/../include -DGEOMYS_SMOLNET -DGEOMYS_DOWNLOAD -DGEOMYS_HTML \
    -DGEOMYS_UTF8 -DGEOMYS_CLIPBOARD -DGEOMYS_MAX_WINDOWS=2 \
    -o "$OUT/page" test_page.c $SRC/gopher.c $SRC/html.c \
    $SRC/smolnet/smolpage.c $SRC/smolnet/smolnet.c $GEMINI
MAC="-w -Dpascal= -Imacstub -I$SRC -I$SRC/../include -DGEOMYS_SMOLNET"
$CC $MAC -DGEOMYS_CACHE -DCACHE_MAX=6 -DGEOMYS_MAX_WINDOWS=2 \
    -o "$OUT/history" test_history.c $SRC/history.c $SRC/cache.c
"$OUT/history"
# An edition without Gemini
$CC $MAC -DGEOMYS_DOWNLOAD -DGEOMYS_HTML -DGEOMYS_UTF8 -DGEOMYS_MAX_WINDOWS=2 \
    -o "$OUT/page-lite" test_page.c $SRC/gopher.c $SRC/html.c \
    $SRC/smolnet/smolpage.c $SRC/smolnet/smolnet.c
for SERVER_ARGS in "--key rsa" "--key ecdsa" "--key ed25519" "--tls12"; do
echo "servers: $SERVER_ARGS"
python3 ../servers.py --gopher-port 27070 --finger-port 27979 \
    --spartan-port 23300 --nex-port 29000 --gemini-port 29650 \
    --gemini-alt-port 29651 $SERVER_ARGS >"$OUT/servers.log" 2>&1 &
SERVERS=$!
trap 'kill $SERVERS 2>/dev/null || true' EXIT
for i in $(seq 50); do
    (exec 3<>/dev/tcp/127.0.0.1/29650) 2>/dev/null && break
    sleep 0.2
done
"$OUT/page"
[ "$SERVER_ARGS" != "--key rsa" ] || "$OUT/page-lite"
kill $SERVERS; wait $SERVERS 2>/dev/null || true
[ -n "$GEMINI" ] || break
done
trap - EXIT
# Identities: a server that knows visitors by certificate
if [ -n "$GEMINI" ] && python3 -c "import OpenSSL" 2>/dev/null; then
    for SERVER_ARGS in "" "--tls12"; do
        echo "identity server $SERVER_ARGS"
        python3 ../identity_server.py --port 29660 $SERVER_ARGS \
            >"$OUT/identity.log" 2>&1 &
        SERVERS=$!
        trap 'kill $SERVERS 2>/dev/null || true' EXIT
        for i in $(seq 50); do
            (exec 3<>/dev/tcp/127.0.0.1/29660) 2>/dev/null && break
            sleep 0.2
        done
        "$OUT/page" identities
        kill $SERVERS; wait $SERVERS 2>/dev/null || true
    done
    trap - EXIT
else
    echo "identity server: skipped, needs pyOpenSSL"
fi
echo "ALL PASSED"
