#!/usr/bin/env bash
# Build the AMOLED 1.75 firmware and send it to the display over Wi-Fi.
#
#   tools/ota_build_push.sh <display-host-or-ip>
#
# Builds with idf.py when ESP-IDF is set up in this shell (IDF_PATH), else in
# the espressif/idf Docker image of the same version. Then tools/ota_push.py
# uploads it and checks the display restarted into it.
#
# Uses sdkconfig.defaults, plus an extra defaults file of your own if
# BAMBUSPHERE_SDKCONFIG_EXTRA=<file> is set. An existing ./sdkconfig wins over
# them: delete it after changing them.
# BAMBUSPHERE_PIN=<pin> if the Web Config PIN lock is on.
set -euo pipefail

host="${1:?usage: tools/ota_build_push.sh <display-host-or-ip>}"
repo="$(cd "$(dirname "$0")/.." && pwd)"
variant=amoled_1_75
build_dir="build-${variant}"
idf_image="espressif/idf:v5.5.4"
defaults="sdkconfig.defaults"
if [ -n "${BAMBUSPHERE_SDKCONFIG_EXTRA:-}" ]; then
  defaults="${defaults};${BAMBUSPHERE_SDKCONFIG_EXTRA}"
fi
build_args=(-B "$build_dir" -DPRINTSPHERE_HW_VARIANT="$variant"
            -DSDKCONFIG_DEFAULTS="$defaults" build)

cd "$repo"
if [ -n "${IDF_PATH:-}" ] && command -v idf.py >/dev/null 2>&1; then
  idf.py "${build_args[@]}"
elif command -v docker >/dev/null 2>&1; then
  docker run --rm -v "$repo":/project -w /project -u "$(id -u):$(id -g)" -e HOME=/tmp \
    "$idf_image" idf.py "${build_args[@]}"
else
  echo "Neither ESP-IDF (IDF_PATH + idf.py) nor Docker is available here." >&2
  exit 1
fi

python3 tools/ota_push.py "$host" "$build_dir/printsphere_idf.bin"
