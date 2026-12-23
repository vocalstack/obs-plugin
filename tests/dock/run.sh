#!/bin/sh
# The dock test: builds the plugin's sources into a program that draws the
# dock off screen (tests/dock/main.cpp), then runs every scenario of
# tests/dock/scenarios.json against a made-up VocalStack on this computer.
#
# macOS: against the libraries the plugin's build leaves under .deps/ (no OBS
# Studio needed). Linux: against the system's libobs and Qt 6, with OBS's
# typeface under .deps/ (tests/fetch-obs-source.sh). Needs cmake and python3.
#
#   tests/dock/run.sh [scenario ...]      all of them when none is named
#
# From the environment, all optional:
#   TEST_OUT       where it is built and where the pictures go (<TEST_OUT>/out)
#   TEST_JOBS      how many files are compiled at once
#   PLUGIN_ROOT    another source tree of the plugin to draw the dock of
#   DOCK_TEST_LIST set: every scenario lists all the dock says
set -e
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
OUT=${TEST_OUT:-${TMPDIR:-/tmp}/vocalstack-obs-tests/dock}
BUILD=$OUT/build
mkdir -p "$OUT"
tests/fetch-obs-source.sh >/dev/null
FONTS=$(ls -d "$ROOT"/.deps/obs-studio-*/frontend/forms/fonts | head -1)

case "$(uname -s)" in
Darwin)
	QT=$(ls -d "$ROOT"/.deps/obs-deps-qt6-* | head -1)
	FRAMEWORKS=${OBS_FRAMEWORKS:-$ROOT/.deps/Frameworks}
	if [ ! -d "$FRAMEWORKS/libobs.framework" ] || [ ! -d "$QT" ]; then
		echo "tests/dock/run.sh: no libobs or Qt under .deps/ (configure the plugin once: cmake --preset macos)" >&2
		exit 2
	fi
	RPATH="$FRAMEWORKS;$ROOT/.deps/lib;$QT/lib"
	for dir in "$ROOT"/.deps/obs-deps-2*/lib; do
		[ -d "$dir" ] && RPATH="$RPATH;$dir"
	done
	cmake -S tests/dock -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_PREFIX_PATH="$QT" -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" \
		-DOBS_INCLUDE_DIRS="$FRAMEWORKS/libobs.framework/Headers;$ROOT/.deps/include/obs" \
		-DOBS_LIBRARIES="-F$FRAMEWORKS;-framework libobs;$ROOT/.deps/lib/obs-frontend-api.dylib" \
		-DOBS_RPATH="$RPATH" ${PLUGIN_ROOT:+-DPLUGIN_ROOT="$PLUGIN_ROOT"} >"$OUT/configure.log" 2>&1 || {
		cat "$OUT/configure.log" >&2
		exit 1
	}
	JOBS=${TEST_JOBS:-$(sysctl -n hw.ncpu)}
	export QT_PLUGIN_PATH="$QT/plugins"
	;;
Linux)
	# libobs starts only with a display to ask about keys: a virtual one
	# where there is none. (The dock itself is drawn off screen either way.)
	if [ -z "$DISPLAY" ] && [ -z "$WAYLAND_DISPLAY" ]; then
		if command -v xvfb-run >/dev/null 2>&1; then
			exec xvfb-run -a sh "$ROOT/tests/dock/run.sh" "$@"
		fi
		echo "tests/dock/run.sh: no display, and no xvfb-run to make one (install xvfb)" >&2
		exit 2
	fi
	HEADERS=${OBS_HEADERS:-/usr/include/obs}
	GENERATOR=
	command -v ninja >/dev/null 2>&1 && GENERATOR="-GNinja"
	LAUNCHER=
	command -v ccache >/dev/null 2>&1 && LAUNCHER="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
	# shellcheck disable=SC2086
	cmake -S tests/dock -B "$BUILD" $GENERATOR $LAUNCHER -DCMAKE_BUILD_TYPE=Release \
		-DOBS_INCLUDE_DIRS="$HEADERS" -DOBS_LIBRARIES="obs;obs-frontend-api" \
		${PLUGIN_ROOT:+-DPLUGIN_ROOT="$PLUGIN_ROOT"} >"$OUT/configure.log" 2>&1 || {
		cat "$OUT/configure.log" >&2
		exit 1
	}
	JOBS=${TEST_JOBS:-$(nproc)}
	;;
*)
	echo "tests/dock/run.sh: macOS and Linux only" >&2
	exit 2
	;;
esac

cmake --build "$BUILD" --parallel "$JOBS" >"$OUT/build.log" 2>&1 || {
	tail -60 "$OUT/build.log" >&2
	echo "tests/dock/run.sh: the dock test did not build (the whole log: $OUT/build.log)" >&2
	exit 1
}
exec python3 tests/dock/run.py --binary "$BUILD/dock-test" --fonts "$FONTS" --out "$OUT/out" "$@"
