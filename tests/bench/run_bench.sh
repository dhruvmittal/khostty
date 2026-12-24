#!/usr/bin/env bash
set -euo pipefail

# Khostty benchmark & baseline capture script.
# Generates a deterministic 20 MiB dense-SGR VT payload (if requested/missing),
# records binary sizes, shared library size, test_worklane timing/RSS, and notes.

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${REPO_ROOT}/build}"
PAYLOAD_PATH="${PAYLOAD_PATH:-/tmp/khostty_bench_20mib_sgr.vt}"
PAYLOAD_BYTES=20971520 # 20 MiB

mkdir -p "$(dirname "${PAYLOAD_PATH}")"

generate_payload() {
    local target="$1"
    local size="$2"
    echo "Generating deterministic ${size}-byte dense-SGR VT payload at ${target}..."
    awk -v target_bytes="${size}" '
    BEGIN {
        esc = sprintf("%c", 27)
        written = 0
        line_no = 0
        # Build one reusable 256-ish byte dense-SGR line template per color cycle
        while (written < target_bytes) {
            fg = 16 + (line_no % 216)
            bg = 232 + (line_no % 24)
            r = (line_no * 37) % 256
            g = (line_no * 73) % 256
            b = (line_no * 139) % 256
            seg = sprintf("%s[1;3;4;38;5;%d;48;5;%dmL%06d %s[38;2;%d;%d;%dmdense-SGR-payload %s[0m\n",
                          esc, fg, bg, line_no, esc, r, g, b, esc)
            len = length(seg)
            if (written + len > target_bytes) {
                rem = target_bytes - written
                printf "%s", substr(seg, 1, rem)
                written += rem
            } else {
                printf "%s", seg
                written += len
            }
            line_no++
        }
    }' > "${target}"
}

if [[ "${1:-}" == "--regen" ]] || [[ ! -f "${PAYLOAD_PATH}" ]] || [[ "$(stat -c '%s' "${PAYLOAD_PATH}")" -ne "${PAYLOAD_BYTES}" ]]; then
    generate_payload "${PAYLOAD_PATH}" "${PAYLOAD_BYTES}"
fi

PAYLOAD_ACTUAL="$(stat -c '%s' "${PAYLOAD_PATH}")"
PAYLOAD_SHA256="$(sha256sum "${PAYLOAD_PATH}" | awk '{print $1}')"

echo "=== Khostty Benchmark Report ==="
echo "Date (UTC): $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
echo "Host: $(uname -srm)"
echo "CPUs: $(nproc 2>/dev/null || echo unknown)"
echo "Git HEAD: $(git -C "${REPO_ROOT}" rev-parse --short HEAD 2>/dev/null || echo unknown)"
echo "Payload: ${PAYLOAD_PATH}"
echo "Payload bytes: ${PAYLOAD_ACTUAL}"
echo "Payload SHA-256: ${PAYLOAD_SHA256}"
echo ""

echo "--- Binary Sizes ---"
for bin in "${BUILD_DIR}/bin/khostty" "${BUILD_DIR}/bin/test_worklane"; do
    if [[ -f "${bin}" ]]; then
        printf "%s: %s bytes (%s)\n" "${bin#"${REPO_ROOT}/"}" "$(stat -c '%s' "${bin}")" "$(du -h "${bin}" | awk '{print $1}')"
    else
        printf "%s: (missing)\n" "${bin#"${REPO_ROOT}/"}"
    fi
done

if [[ -f "${BUILD_DIR}/bin/khostty" ]] && command -v ldd >/dev/null 2>&1; then
    bridge_lib="$(ldd "${BUILD_DIR}/bin/khostty" 2>/dev/null | awk '!found && /ghostty-internal\.so|libghostty-vt\.so/ {found=1; print $3}')"
    if [[ -n "${bridge_lib}" && -f "${bridge_lib}" ]]; then
        printf "VT library (%s): %s bytes (%s)\n" "${bridge_lib}" "$(stat -c '%s' "${bridge_lib}")" "$(du -h "${bridge_lib}" | awk '{print $1}')"
    fi
fi
echo ""

TIME_BIN=""
if command -v /run/current-system/sw/bin/time >/dev/null 2>&1; then
    TIME_BIN="/run/current-system/sw/bin/time"
elif command -v /usr/bin/time >/dev/null 2>&1; then
    TIME_BIN="/usr/bin/time"
fi

echo "--- test_worklane (QT_QPA_PLATFORM=offscreen) ---"
if [[ -x "${BUILD_DIR}/bin/test_worklane" ]]; then
    if [[ -n "${TIME_BIN}" ]]; then
        OUT="$(QT_QPA_PLATFORM=offscreen "${TIME_BIN}" -v "${BUILD_DIR}/bin/test_worklane" 2>&1)"
        echo "${OUT}" | grep -E '^(Totals:|	Elapsed|	User time|	System time|	Maximum resident|	Exit status)' || true
    else
        QT_QPA_PLATFORM=offscreen "${BUILD_DIR}/bin/test_worklane" 2>&1 | grep -E '^Totals:' || true
    fi
else
    echo "test_worklane missing"
fi
echo ""

echo "--- VT Throughput / Cold-Start / RSS Notes ---"
echo "Note: Baseline (pre-A2) uses QOpenGLWidget + libghostty-bridge (ghostty-internal.so),"
echo "which cannot render or ingest headless VT frames under QT_QPA_PLATFORM=offscreen."
echo "Cold-start wall time and idle/peak RSS for interactive GUI runs should be measured"
echo "on a Wayland/Plasma session with: ${TIME_BIN:-/usr/bin/time} -v ${BUILD_DIR}/bin/khostty"
echo "and 20 MiB dense-SGR throughput with: cat ${PAYLOAD_PATH}"
