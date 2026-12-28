#!/bin/bash
# run_tests.sh - tests for src/tls: native with sanitizers, then a
# big-endian 68000 build under qemu.
#
# Needs gcc, openssl 3, python3 with 'cryptography'; for the second half
# m68k-linux-gnu-gcc and qemu-m68k (skipped when missing).
# Environment: FUZZ (iterations per recording, default 300), SKIP68=1,
# KEEP=1 (keep the work directory).
set -u
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
work=$(mktemp -d /tmp/stls.XXXXXX)
srv=
cleanup() { [ -n "$srv" ] && kill "$srv" 2>/dev/null; [ -n "${KEEP:-}" ] || rm -rf "$work"; }
trap cleanup EXIT
fails=0
fail() { echo "FAIL: $*"; fails=$((fails + 1)); }

list() { sed -n "/set($1/,/^)/p" "$root/src/tls/sources.cmake" | grep '^ '; }
inc=$(list GEOMYS_TLS_INCLUDES | sed "s|^ *|-I$root/|")
wrap="-Wl,--wrap=malloc,--wrap=free"

build() { # dir cc cflags ldflags
	local d=$work/$1 cc=$2 cf=$3 lf=$4
	mkdir -p "$d/o"
	list GEOMYS_TLS_SOURCES | sed "s|^ *|$root/|" | xargs -P2 -I{} sh -c \
		"$cc $cf -Wall -Wextra -Werror -ffunction-sections -fdata-sections $(echo $inc) -c {} -o $d/o/\$(basename {} .c).o" \
		|| { echo "compile failed"; exit 1; }
	(cd "$d/o" && ar crs ../lib.a ./*.o 2>/dev/null) || exit 1
	$cc $cf -Wall -Wextra $inc "$here/stls_client.c" "$d/lib.a" $lf $wrap -o "$d/client" || exit 1
	$cc $cf -Wall -Wextra $inc "$here/unit.c" "$d/lib.a" $lf -o "$d/unit" || exit 1
}

# interop NAME SERVER-ARGS CLIENT-ARGS EXPECTED-REGEX
interop() {
	local name=$1 sargs=$2 cargs=$3 want=$4 port out fp
	port=$((20000 + RANDOM % 20000))
	(cd "$work/www" && exec openssl s_server -accept 127.0.0.1:$port -WWW -quiet $sargs) \
		>"$work/srv.log" 2>&1 &
	srv=$!
	for _ in 1 2 3 4 5 6 7 8 9 10; do
		sleep 0.1
		(exec 3<>/dev/tcp/127.0.0.1/$port) 2>/dev/null && break
	done
	out=$($run -s localhost -q "GET /big.bin HTTP/1.0" $cargs 127.0.0.1 $port 2>&1)
	kill $srv; wait $srv 2>/dev/null; srv=
	if echo "$out" | grep -Eq "$want"; then
		echo "ok   $name: $(echo "$out" | sed 's/ sha=.*fp=[0-9a-f]*//; s/ text=.*//')"
	else
		fail "$name: $out"; cat "$work/srv.log"
	fi
}

cert() { # name keyspec... ; self-signed
	local n=$1; shift
	openssl req -x509 -newkey "$@" -nodes -keyout "$work/$n.key" -out "$work/$n.pem" \
		-days 30 -subj /CN=localhost 2>/dev/null || fail "making $n"
}

suite() {
	local v13="state=2 err=0 ver=.TLS 1.3. retried=0 body=300045 sha=$body"
	local v12="state=2 err=0 ver=.TLS 1.2. retried=0 body=300045 sha=$body"
	local back="state=2 err=0 ver=.TLS 1.2. retried=1 body=300045 sha=$body"
	local k fp
	for k in ec256 rsa2048 rsa4096 ed25519 ec384 ec521; do
		fp=$(openssl x509 -in "$work/$k.pem" -outform der | sha256sum | cut -d' ' -f1)
		interop "1.3 $k" "$(ck $k)" "" "$v13 fp=$fp"
	done
	for k in ec256 rsa2048 rsa4096 ec384 ec521; do
		fp=$(openssl x509 -in "$work/$k.pem" -outform der | sha256sum | cut -d' ' -f1)
		interop "1.2 $k" "$(ck $k)" "-2" "$v12 fp=$fp"
	done
	for k in TLS_AES_128_GCM_SHA256 TLS_CHACHA20_POLY1305_SHA256; do
		interop "1.3 $k" "$(ck ec256) -ciphersuites $k" "" "$v13"
	done
	for k in ECDHE-ECDSA-AES128-GCM-SHA256 ECDHE-ECDSA-AES256-GCM-SHA384 ECDHE-ECDSA-CHACHA20-POLY1305; do
		interop "1.2 $k" "$(ck ec256) -cipher $k" "-2" "$v12"
	done
	for k in ECDHE-RSA-AES128-GCM-SHA256 ECDHE-RSA-AES256-GCM-SHA384 ECDHE-RSA-CHACHA20-POLY1305; do
		interop "1.2 $k" "$(ck rsa2048) -cipher $k" "-2" "$v12"
	done
	interop "1.3 HRR to P-256" "$(ck ec256) -groups P-256" "" "$v13"
	interop "1.3 HRR to P-384" "$(ck ec256) -groups P-384" "" "$v13"
	interop "1.2 P-256 only" "$(ck ec256) -groups P-256" "-2" "$v12"
	interop "1.2 P-384 only" "$(ck ec256) -groups P-384" "-2" "$v12"
	interop "fallback to 1.2" "$(ck ec256) -tls1_2" "" "$back"
	interop "1.3 client cert asked" "$(ck ec256) -verify 1" "" "$v13"
	interop "1.2 client cert asked" "$(ck ec256) -verify 1" "-2" "$v12"
	interop "1.3 client cert required" "$(ck ec256) -Verify 1 -verify_return_error" "" "state=3 err=372 "
	interop "1.3 only AES-256 (unsupported) refused" "$(ck ec256) -ciphersuites TLS_AES_256_GCM_SHA384 -tls1_3" "-n" "state=4 "
	# Identities. s_server -WWW only sends a page if its check passes, and
	# trusts exactly the certificate the client writes to id.der.
	export STLS_FP STLS_CERT_OUT=$work/id.der
	STLS_FP=$(openssl x509 -in "$work/ec256.pem" -outform der | sha256sum | cut -d' ' -f1)
	$run -i Gus -P /dev/null 127.0.0.1 1 >/dev/null
	openssl x509 -inform der -in "$work/id.der" -out "$work/id.pem" || fail "identity is no certificate"
	openssl verify -check_ss_sig -partial_chain -CAfile "$work/id.pem" "$work/id.pem" >/dev/null || fail "identity signature"
	openssl x509 -in "$work/id.pem" -noout -subject -nameopt utf8 | grep -q "CN *= *Gus" || fail "identity name"
	openssl x509 -in "$work/id.pem" -noout -checkend 3000000000 >/dev/null || fail "identity expires"
	local must="$(ck ec256) -CAfile $work/id.pem -partial_chain -Verify 1 -verify_return_error"
	interop "1.3 identity" "$must" "-i Gus" "$v13.* id=2"
	interop "1.2 identity" "$must" "-2 -i Gus" "$v12.* id=2"
	interop "1.2 identity, SHA-384 only" "$must -client_sigalgs ECDSA+SHA384" "-2 -i Gus" "$v12.* id=2"
	interop "1.3 identity after HRR" "$must -groups P-256" "-i Gus" "$v13.* id=2"
	interop "1.3 identity kept from a stranger" "$must" "-i Gus -I" "state=3 err=372 .* id=1"
	interop "1.2 identity kept from a stranger" "$must" "-2 -i Gus -I" "state=3 .* id=1"
	interop "1.3 identity not asked for" "$(ck ec256)" "-i Gus" "$v13.* id=0"
	interop "1.3 identity type not taken" "$(ck ec256) -verify 1 -client_sigalgs RSA-PSS+SHA256" "-i Gus" "$v13.* id=1"
	if [ "$1" = native ]; then
		interop "1.3 one byte at a time" "$(ck ec256)" "-c 1 -r 1" "$v13"
		interop "1.2 one byte at a time" "$(ck rsa2048)" "-2 -c 1 -r 1" "$v12"
		interop "1.2 Ed25519 (unsupported) refused" "$(ck ed25519) -tls1_2" "" "state=3 "
		interop "cancel in key generation" "$(ck ec256)" "-a 3" "state=3 err=2 .*heap"
		interop "cancel in signature check" "$(ck ec256)" "-a 700" "state=3 err=2 "
		for k in 300 900 1100 1300 1500; do
			interop "cancel at $k, with identity" "$must" "-a $k -i Gus" "(state=3 err=2 |identity err=2)"
		done
		interop "1.2 cancel" "$(ck ec256)" "-2 -a 400" "state=3 err=2 "
	fi
}
ck() { echo "-cert $work/$1.pem -key $work/$1.key"; }

mkdir "$work/www"
head -c 300000 /dev/urandom > "$work/www/big.bin"
body=$( (printf 'HTTP/1.0 200 ok\r\nContent-type: text/plain\r\n\r\n'; cat "$work/www/big.bin") | sha256sum | cut -d' ' -f1)
cert ec256 ec -pkeyopt ec_paramgen_curve:P-256
cert ec384 ec -pkeyopt ec_paramgen_curve:P-384
cert ec521 ec -pkeyopt ec_paramgen_curve:P-521
cert rsa2048 rsa:2048
cert rsa4096 rsa:4096
cert ed25519 ed25519

echo "== native, AddressSanitizer and UBSan"
build native gcc "-g -O1 -DBR_MUL15_CHECK=1 -fsanitize=address,undefined -fno-sanitize-recover=undefined" ""
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined $inc \
	"$here/fuzz.c" -Wl,--allow-multiple-definition "$work/native/lib.a" -o "$work/fuzz" || exit 1
run=$work/native/client
python3 "$here/vectors.py" 16 "$work/native/unit" || fail vectors
suite native
python3 "$here/evil_server.py" "$run" > "$work/evil.log" || fail "evil server"
grep -v '^ok' "$work/evil.log"

echo "== recordings and fuzzing"
rec() { run_save=$run; run="$run -R $work/$1.rec"; interop "record $1" "$2" "$3" "state=2"; run=$run_save; }
cp "$work/www/big.bin" "$work/big.keep"; head -c 3000 "$work/big.keep" > "$work/www/big.bin"
rec ec13 "$(ck ec256)" ""; rec rsa13 "$(ck rsa2048) -verify 1" ""; rec ed13 "$(ck ed25519)" ""
rec hrr13 "$(ck ec256) -groups P-256 -ciphersuites TLS_AES_128_GCM_SHA256" ""
rec ec12 "$(ck ec256)" "-2"; rec rsa12 "$(ck rsa2048) -verify 1" "-2"
cp "$work/big.keep" "$work/www/big.bin"
(cd "$work" && ./fuzz "${FUZZ:-300}" ec13.rec rsa13.rec ed13.rec hrr13.rec ec12.rec rsa12.rec) || fail fuzz

echo "== damaged TLS 1.2 recordings (TLS 1.3 ones: evil_server.py)"
tamper() { # what input expected-regex
	python3 "$here/tamper12.py" "$1" "$work/$2.rec" "$work/t.rec" || fail "tamper12.py"
	local out; out=$($run -2 -s localhost -P "$work/t.rec")
	if echo "$out" | grep -Eq "$3"; then echo "ok   $2 $1"; else fail "$2 $1: $out"; fi
}
for r in ec12 rsa12; do
	tamper none $r "state=2 err=0 .*body=3045"
	tamper signature $r "state=3 err=10 .*body=0"
	tamper finished $r "state=3 err=7 .*body=0"
	tamper data $r "state=3 err=7 "
	tamper no_close_notify $r "state=3 err=1 .*body=3045"
	tamper cut_record $r "state=3 err=1 "
	tamper eof_in_flight $r "state=3 err=5 .*body=0"
done

echo "== running out of memory"
for i in 1 2 3 4; do for f in "" -2; do
	$run $f -s localhost -f $i -P "$work/$([ -z "$f" ] && echo ec13 || echo ec12).rec" > "$work/oom.log" 2>&1
	r=$?; [ $r -lt 99 ] || fail "malloc failure $i $f: $(tail -3 "$work/oom.log")"
done; done; echo "ok   malloc failures"

if [ -n "${SKIP68:-}" ] || ! command -v qemu-m68k >/dev/null || ! command -v m68k-linux-gnu-gcc >/dev/null; then
	echo "== 68000 build skipped"
else
	echo "== big-endian, -m68000, under qemu-m68k"
	build m68k m68k-linux-gnu-gcc "-m68000 -Os" "-static -Wl,--gc-sections"
	run="qemu-m68k $work/m68k/client"
	python3 "$here/vectors.py" 3 qemu-m68k "$work/m68k/unit" || fail "m68k vectors"
	suite m68k
	python3 "$here/evil_server.py" qemu-m68k "$work/m68k/client" > "$work/evil.log" || fail "m68k evil server"
	grep -v '^ok' "$work/evil.log"
	echo "== time for one handshake under qemu-m68k"
	for r in ec13 rsa13 ed13 ec12; do
		f=; [ $r = ec12 ] && f=-2
		s=$(date +%s%N); $run $f -s localhost -P "$work/$r.rec" >/dev/null; e=$(date +%s%N)
		echo "$r: $(((e - s) / 1000000)) ms"
	done
fi
echo; [ $fails = 0 ] && echo "ALL PASSED" || echo "$fails FAILED"
exit $((fails != 0))
