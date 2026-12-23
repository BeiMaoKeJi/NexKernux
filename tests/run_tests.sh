#!/bin/sh
# End-to-end checks for the primitives. Builds a synthetic stripped blob,
# then verifies recovery, patching, hooking and syscall table handling.
set -e
cd "$(dirname "$0")/.."

BIN=./build/nexkernux
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

fail() { echo "FAIL: $*"; exit 1; }

[ -x "$BIN" ] || { echo "build first: make"; exit 1; }
gcc -O2 -std=c11 -o "$TMP/mkfixture" tests/mkfixture.c
"$TMP/mkfixture" "$TMP/fixture.img" >/dev/null

echo "== 1. header + symbol recovery"
"$BIN" info "$TMP/fixture.img" | grep -q "300 recovered" || fail "symbols not recovered"
"$BIN" sym "$TMP/fixture.img" _stext | grep -q "0xffffffc008001000  _stext" || fail "_stext wrong"
"$BIN" sym "$TMP/fixture.img" do_exit | grep -q "do_exit" || fail "do_exit missing"
echo "   ok"

echo "== 2. static patch"
"$BIN" patch "$TMP/fixture.img" _stext "200080d2c0035fd6" -o "$TMP/p.img" >/dev/null
"$BIN" diff "$TMP/fixture.img" "$TMP/p.img" | grep -q "1 range(s), 8 byte(s)" || fail "patch diff unexpected"
echo "   ok"

echo "== 3. inline hook"
"$BIN" hook "$TMP/fixture.img" do_exit 0xffffffc008009000 -o "$TMP/h.img" >/dev/null
"$BIN" diff "$TMP/fixture.img" "$TMP/h.img" | grep -q "16 byte(s)" || fail "hook did not write 16 bytes"
# live bytes must start with LDR x16,#8 ; BR x16
( "$BIN" hook "$TMP/fixture.img" do_exit 0xffffffc008009000 -o "$TMP/h.img" | grep -q "5000005800021fd6" ) || fail "jump stub wrong"
echo "   ok"

echo "== 4. syscall table"
"$BIN" scan "$TMP/fixture.img" | grep -q "300 entries" || fail "systab not found"
"$BIN" syshook "$TMP/fixture.img" 0 0xffffffc00800a000 -o "$TMP/s.img" | grep -q "nr 0" || fail "syscall hook failed"
echo "   ok"

echo "== 5. missing symbol is an error, not a crash"
if "$BIN" patch "$TMP/fixture.img" no_such_symbol "00" -o "$TMP/x.img" 2>/dev/null; then
    fail "patching a missing symbol should fail"
fi
echo "   ok"

echo "all NexKernux tests passed"
