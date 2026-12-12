#!/bin/sh
# Synthetic self-test for scripts/run_p1_baseline.sh. It does not boot QEMU.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
WRAPPER=$SCRIPT_DIR/run_p1_baseline.sh
TMP=$(mktemp -d "${TMPDIR:-/tmp}/p1-wrapper-test.XXXXXX") || exit 2
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

: >"$TMP/opensbi.bin"
: >"$TMP/Image"
: >"$TMP/rootfs.cpio.gz"

cat >"$TMP/qemu" <<'EOF'
#!/bin/sh
case ${P1_FAKE_CASE:-pass} in
pass)
  cat <<'LOG'
OpenSBI v1.9
Linux version 6.12.120 (synthetic test)
STAGE initramfs-mounted
STAGE init-start
BusyBox v1.37.0 (synthetic test)
STAGE busybox-ready
BASELINE_OK
LOG
  ;;
missing-ok)
  cat <<'LOG'
OpenSBI v1.9
Linux version 6.12.120 (synthetic test)
STAGE initramfs-mounted
STAGE init-start
BusyBox v1.37.0 (synthetic test)
STAGE busybox-ready
LOG
  ;;
out-of-order)
  cat <<'LOG'
OpenSBI v1.9
Linux version 6.12.120 (synthetic test)
STAGE initramfs-mounted
STAGE init-start
BusyBox v1.37.0 (synthetic test)
BASELINE_OK
STAGE busybox-ready
LOG
  ;;
baseline-fail)
  cat <<'LOG'
OpenSBI v1.9
Linux version 6.12.120 (synthetic test)
STAGE initramfs-mounted
STAGE init-start
BusyBox v1.37.0 (synthetic test)
BASELINE_FAIL synthetic negative control
LOG
  ;;
*)
  echo "unknown synthetic case" >&2
  exit 99
  ;;
esac
exit 0
EOF
chmod +x "$TMP/qemu"

failures=0

run_case() {
  name=$1
  expected=$2
  fake=$3
  opensbi=$TMP/opensbi.bin
  if [ "${4:-}" = "missing-artifact" ]; then
    opensbi=$TMP/absent
  fi

  out=$TMP/$name.out
  (
    P1_ROOT=$TMP
    P1_QEMU=$TMP/qemu
    P1_OPENSBI=$opensbi
    P1_KERNEL=$TMP/Image
    P1_INITRD=$TMP/rootfs.cpio.gz
    P1_INIT=/init
    P1_LOG=$TMP/$name.log
    P1_TIMEOUT=5
    P1_FAKE_CASE=$fake
    export P1_ROOT P1_QEMU P1_OPENSBI P1_KERNEL P1_INITRD
    export P1_INIT P1_LOG P1_TIMEOUT P1_FAKE_CASE
    "$WRAPPER"
  ) >"$out" 2>&1
  status=$?

  if [ "$status" -ne "$expected" ]; then
    echo "FAIL: $name: status $status, expected $expected" >&2
    sed -n '1,80p' "$out" >&2
    failures=$((failures + 1))
    return
  fi

  case $name in
  pass)
    grep -q "P1 RUN STATUS: 0" "$out" || {
      echo "FAIL: pass: missing success status" >&2
      failures=$((failures + 1))
      return
    }
    ;;
  missing-ok)
    grep -q "missing marker: BASELINE_OK" "$out" || {
      echo "FAIL: missing-ok: wrong diagnostic" >&2
      failures=$((failures + 1))
      return
    }
    ;;
  out-of-order)
    grep -q "out-of-order marker" "$out" || {
      echo "FAIL: out-of-order: wrong diagnostic" >&2
      failures=$((failures + 1))
      return
    }
    ;;
  baseline-fail)
    grep -q "BASELINE_FAIL present" "$out" || {
      echo "FAIL: baseline-fail: wrong diagnostic" >&2
      failures=$((failures + 1))
      return
    }
    if grep -q "BASELINE_OK" "$TMP/$name.log"; then
      echo "FAIL: baseline-fail: BASELINE_OK present" >&2
      failures=$((failures + 1))
      return
    fi
    ;;
  missing-artifact)
    grep -q "missing artifact" "$out" || {
      echo "FAIL: missing-artifact: wrong diagnostic" >&2
      failures=$((failures + 1))
      return
    }
    ;;
  esac

  echo "PASS: $name (status $status)"
}

run_case pass 0 pass
run_case missing-ok 1 missing-ok
run_case out-of-order 1 out-of-order
run_case baseline-fail 1 baseline-fail
run_case missing-artifact 2 pass missing-artifact

if [ "$failures" -ne 0 ]; then
  echo "$failures synthetic self-test(s) failed" >&2
  exit 1
fi

echo "5/5 synthetic self-tests passed"
exit 0
