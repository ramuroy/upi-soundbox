#!/usr/bin/env bash
# build.sh - build one of the three configurations, each in its own folder.
#
#   ./build.sh dev       build/dev      a board on the bench
#   ./build.sh qemu      build/qemu     the emulator (qemu/run.py)
#   ./build.sh qemu-next build/qemu-next  the same under the version "<version>-next",
#                                       to test updates with
#   ./build.sh qemu-nvs  build/qemu-nvs   the same with the release build's encrypted NVS
#   ./build.sh release   build/release  unsigned; see README.md before use
#
# Anything after the name goes to idf.py instead of "build":
#   ./build.sh dev -p /dev/ttyACM0 flash monitor
#
# Needs ESP-IDF v6.1.1 in the environment (. $IDF_PATH/export.sh).
set -euo pipefail
cd "$(dirname "$0")"
kind=${1:-}
case "$kind" in
    dev | qemu | release) shift; config="sdkconfig.$kind"; extra=() ;;
    qemu-nvs) shift; config="sdkconfig.qemu;sdkconfig.qemu-nvs"; extra=() ;;
    qemu-next) shift; config=sdkconfig.qemu; extra=(-D "PROJECT_VER=$(cat version.txt)-next") ;;
    *) sed -n '2,16p' "$0" >&2; exit 2 ;;
esac
command -v idf.py >/dev/null || { echo "ESP-IDF is not in the environment." >&2; exit 2; }
if [ "$kind" = release ]; then
    for arg in "$@"; do
        case "$arg" in
            *flash*) echo "A release image is flashed by hand, after signing: README.md." >&2; exit 2 ;;
        esac
    done
fi
[ $# -gt 0 ] || set -- build
# ESP-IDF reads the defaults only when it makes the sdkconfig. A build folder from
# before a change of the defaults would quietly keep the old options.
made="build/$kind/sdkconfig"
for file in sdkconfig.defaults ${config//;/ }; do
    if [ -f "$made" ] && [ "$file" -nt "$made" ]; then
        echo "$file has changed: a new configuration is made for build/$kind" >&2
        mv -f "$made" "$made.before"
    fi
done
exec idf.py -B "build/$kind" \
    -D SDKCONFIG="build/$kind/sdkconfig" \
    -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;$config" \
    "${extra[@]}" "$@"
