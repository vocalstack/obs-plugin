#!/bin/sh
# Builds and runs the tests that need only libobs and Qt (no OBS window, no
# network), then checks the translations against the source (python3).
#
# macOS: against OBS.app's own libraries when OBS Studio is in /Applications,
# else against the ones the plugin's build leaves under .deps/ (as on a CI
# runner, after `cmake --preset macos-ci`). Linux: against the system's
# libobs and Qt 6 (the packages .github/scripts/utils.zsh/setup_ubuntu
# installs), with libcaption's source under .deps/ (tests/fetch-obs-source.sh).
#
# From the environment, all optional:
#   OBS_FRAMEWORKS  macOS: the folder holding libobs.framework
#   OBS_HEADERS     Linux: the folder holding obs.h (/usr/include/obs)
#   TEST_OUT        where the test programs are built
#   TEST_JOBS       how many are compiled at once
set -e
cd "$(dirname "$0")/.."
ROOT=$(pwd)
OUT=${TEST_OUT:-${TMPDIR:-/tmp}/vocalstack-obs-tests}
mkdir -p "$OUT"

LIBCAPTION=$(ls -d .deps/obs-studio-*/deps/libcaption 2>/dev/null | head -1)
if [ -z "$LIBCAPTION" ]; then
	echo "tests/run.sh: no libcaption source under .deps/ (run tests/fetch-obs-source.sh, or build the plugin once)" >&2
	exit 2
fi

case "$(uname -s)" in
Darwin)
	CXX="clang++ -std=c++17"
	CC=clang
	if [ -z "$OBS_FRAMEWORKS" ]; then
		OBS_FRAMEWORKS=/Applications/OBS.app/Contents/Frameworks
		[ -d "$OBS_FRAMEWORKS/libobs.framework" ] || OBS_FRAMEWORKS=$ROOT/.deps/Frameworks
	fi
	OBS=$OBS_FRAMEWORKS
	INC=$(ls -d .deps/obs-studio-*/libobs | head -1)
	CFG=$(dirname "$(ls .deps/obs-studio-*/build_*/config/obsconfig.h | head -1)")
	QT=$(ls -d .deps/obs-deps-qt6-*/lib | head -1)
	MOC=$(ls .deps/obs-deps-qt6-*/libexec/moc | head -1)
	OBS_INC="-I$INC -I$CFG"
	OBS_LIB="-F$OBS -framework libobs"
	QT_INC="-fPIC -F$QT -I$QT/QtCore.framework/Headers"
	QT_GUI_INC="-I$QT/QtGui.framework/Headers"
	QT_NET_INC="-I$QT/QtNetwork.framework/Headers"
	QT_LIB="-F$OBS -framework QtCore"
	QT_GUI_LIB="-framework QtGui"
	QT_NET_LIB="-framework QtNetwork"
	RPATH="-Wl,-rpath,$OBS"
	# OBS.app carries Qt and FFmpeg beside libobs; the build's own libobs
	# finds them where the build unpacked them.
	if [ ! -d "$OBS/QtCore.framework" ]; then
		RPATH="$RPATH -Wl,-rpath,$ROOT/$QT"
		for dir in "$ROOT"/.deps/obs-deps-2*/lib; do
			[ -d "$dir" ] && RPATH="$RPATH -Wl,-rpath,$dir"
		done
	fi
	# Symbols a test never reaches (the API behind the updater) stay open.
	LOOSE="-Wl,-undefined,dynamic_lookup"
	JOBS=${TEST_JOBS:-$(sysctl -n hw.ncpu)}
	;;
Linux)
	CXX="${CXX:-c++} -std=c++17"
	CC=${CC:-cc}
	for pkg in Qt6Core Qt6Gui Qt6Network libcurl; do
		pkg-config --exists "$pkg" || {
			echo "tests/run.sh: pkg-config finds no $pkg (see .github/scripts/utils.zsh/setup_ubuntu for the packages)" >&2
			exit 2
		}
	done
	MOC=$(pkg-config --variable=libexecdir Qt6Core)/moc
	[ -x "$MOC" ] || MOC=/usr/lib/qt6/libexec/moc
	# libobs's own libobs.pc names /usr/include and the flags OBS itself was
	# built with (-Werror, a C standard): the headers' folder is given here.
	OBS_HEADERS=${OBS_HEADERS:-/usr/include/obs}
	[ -f "$OBS_HEADERS/obs.h" ] || {
		echo "tests/run.sh: no obs.h in $OBS_HEADERS (install obs-studio, or set OBS_HEADERS)" >&2
		exit 2
	}
	OBS_INC="-I$OBS_HEADERS -DHAVE_OBSCONFIG_H"
	OBS_LIB="-lobs"
	QT_INC="-fPIC $(pkg-config --cflags Qt6Core) $(pkg-config --cflags libcurl)"
	QT_GUI_INC=$(pkg-config --cflags Qt6Gui)
	QT_NET_INC=$(pkg-config --cflags Qt6Network)
	QT_LIB=$(pkg-config --libs Qt6Core)
	QT_GUI_LIB=$(pkg-config --libs Qt6Gui)
	QT_NET_LIB=$(pkg-config --libs Qt6Network)
	RPATH=
	LOOSE="-Wl,--unresolved-symbols=ignore-all -Wl,-z,lazy"
	# libobs starts only with a display to ask about keys: a virtual one
	# where there is none (a CI runner, a container).
	if [ -z "$DISPLAY" ] && [ -z "$WAYLAND_DISPLAY" ]; then
		if command -v xvfb-run >/dev/null 2>&1; then
			exec xvfb-run -a sh "$ROOT/tests/run.sh" "$@"
		fi
		echo "tests/run.sh: no display, and no xvfb-run to make one (install xvfb)" >&2
		exit 2
	fi
	JOBS=${TEST_JOBS:-$(nproc)}
	;;
*)
	echo "tests/run.sh: macOS and Linux only" >&2
	exit 2
	;;
esac

# Each test is one `build` line: compiled a few at a time, then run in the
# order they are listed. The first that fails to build or to pass stops the run.
running=0
pids=
TESTS=
gather() {
	for pid in $pids; do
		wait "$pid" || {
			echo "tests/run.sh: a test did not build" >&2
			# shellcheck disable=SC2086
			kill $pids 2>/dev/null || true
			exit 1
		}
	done
	pids=
	running=0
}
# build <name> <compile flags> <link flags> <sources...>
build() {
	name=$1
	cflags=$2
	libs=$3
	shift 3
	TESTS="$TESTS $name"
	# shellcheck disable=SC2086
	$CXX $cflags "$@" -o "$OUT/$name" $libs &
	pids="$pids $!"
	running=$((running + 1))
	[ "$running" -lt "$JOBS" ] || gather
}

for header in updater native-auth caption-track; do
	"$MOC" -I src "src/$header.hpp" -o "$OUT/moc_$header.cpp"
done
rm -f "$OUT"/session-*.cpp
for header in api session vocalstack-output websocket caption-track caption-feeds; do
	"$MOC" -I src "src/$header.hpp" -o "$OUT/session-$header.cpp"
done
$CC -c -I"$LIBCAPTION/caption" "$LIBCAPTION/src/eia608_from_utf8.c" -o "$OUT/eia608_from_utf8.o"

build source-logic-test "$OBS_INC" "$OBS_LIB $RPATH" tests/source-logic-test.cpp src/source-logic.cpp
build settings-test "$OBS_INC $QT_INC" "$OBS_LIB $QT_LIB $RPATH" \
	tests/settings-test.cpp src/settings.cpp src/saved-workspaces.cpp src/workspace.cpp src/caption-plan.cpp src/cc608.cpp
build saved-workspaces-test "-Isrc $QT_INC" "$QT_LIB $RPATH" \
	tests/saved-workspaces-test.cpp src/saved-workspaces.cpp src/workspace.cpp
build balance-test "$QT_INC" "$QT_LIB $RPATH" tests/balance-test.cpp
build cutoff-test "$QT_INC" "$QT_LIB $RPATH" tests/cutoff-test.cpp src/cutoff.cpp
build start-view-test "" "" tests/start-view-test.cpp src/start-view.cpp
build meter-test "" "" tests/meter-test.cpp
build cc608-test "$QT_INC" "$QT_LIB $RPATH" tests/cc608-test.cpp src/cc608.cpp "$OUT/eia608_from_utf8.o"
build cc-languages-test "$QT_INC $QT_GUI_INC" "$QT_LIB $QT_GUI_LIB $RPATH" \
	tests/cc-languages-test.cpp src/cc-languages.cpp src/caption-plan.cpp src/cc608.cpp
build silence-test "$QT_INC" "$QT_LIB $RPATH" tests/silence-test.cpp src/silence.cpp
build updater-test "-Isrc $OBS_INC $QT_INC $QT_NET_INC" "$QT_LIB $RPATH $LOOSE" \
	tests/updater-test.cpp src/updater.cpp "$OUT/moc_updater.cpp"
build last-language-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/last-language-test.cpp
build metadata-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/metadata-test.cpp
build heard-languages-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/heard-languages-test.cpp
build native-auth-test "-Isrc $QT_INC" "$QT_LIB $RPATH" \
	tests/native-auth-test.cpp src/native-auth.cpp src/workspace.cpp "$OUT/moc_native-auth.cpp"
build connect-url-test "$QT_INC" "$QT_LIB $RPATH" tests/connect-url-test.cpp src/connect-url.cpp
build caption-plan-test "$QT_INC" "$QT_LIB $RPATH" tests/caption-plan-test.cpp src/caption-plan.cpp src/cc608.cpp
build language-search-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/language-search-test.cpp
build language-choice-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/language-choice-test.cpp
build spoken-language-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/spoken-language-test.cpp
build captions-strip-test "-Isrc $QT_INC" "$QT_LIB $RPATH" tests/captions-strip-test.cpp
build language-grid-test "" "" tests/language-grid-test.cpp src/language-grid.cpp
build credit-test "$QT_INC" "$QT_LIB $RPATH" tests/credit-test.cpp src/credit.cpp
build caption-track-test "-Isrc $QT_INC" "$QT_LIB $RPATH" \
	tests/caption-track-test.cpp src/caption-track.cpp "$OUT/moc_caption-track.cpp"
build session-start-test "-Isrc $OBS_INC $QT_INC $QT_NET_INC" "$OBS_LIB $QT_LIB $QT_NET_LIB $RPATH" \
	tests/session-start-test.cpp src/session.cpp src/caption-track.cpp src/silence.cpp src/cutoff.cpp \
	"$OUT"/session-*.cpp
build plural-test "$QT_INC" "$QT_LIB $RPATH" tests/plural-test.cpp
build translator-test "$QT_INC" "$QT_LIB $RPATH" tests/translator-test.cpp src/translator.cpp
gather

for test in $TESTS; do
	"$OUT/$test"
done

# Every string of the interface has its note for translators, and every
# translation file fits the source (tests/translations/check.py).
python3 tests/translations/check.py
