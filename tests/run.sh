#!/bin/sh
# Builds and runs the tests that need only libobs (and QtCore), against
# OBS.app's own libraries. macOS; OBS Studio in /Applications.
set -e
cd "$(dirname "$0")/.."
OBS=/Applications/OBS.app/Contents/Frameworks
INC=$(ls -d .deps/obs-studio-*/libobs | head -1)
CFG=$(dirname "$(ls .deps/obs-studio-*/build_*/config/obsconfig.h | head -1)")
OUT=${TMPDIR:-/tmp}/vocalstack-obs-tests
mkdir -p "$OUT"
clang++ -std=c++17 -I"$INC" -I"$CFG" -F"$OBS" -framework libobs -Wl,-rpath,"$OBS" \
	tests/source-logic-test.cpp src/source-logic.cpp -o "$OUT/source-logic-test"
"$OUT/source-logic-test"
QT=$(ls -d .deps/obs-deps-qt6-*/lib | head -1)
clang++ -std=c++17 -fPIC -I"$INC" -I"$CFG" -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework libobs \
	-framework QtCore -Wl,-rpath,"$OBS" tests/settings-test.cpp src/settings.cpp src/saved-workspaces.cpp src/workspace.cpp src/caption-plan.cpp src/cc608.cpp \
	-o "$OUT/settings-test"
"$OUT/settings-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/saved-workspaces-test.cpp src/saved-workspaces.cpp src/workspace.cpp -o "$OUT/saved-workspaces-test"
"$OUT/saved-workspaces-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/cutoff-test.cpp src/cutoff.cpp -o "$OUT/cutoff-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/balance-test.cpp -o "$OUT/balance-test"
"$OUT/balance-test"
"$OUT/cutoff-test"
clang++ -std=c++17 tests/meter-test.cpp -o "$OUT/meter-test"
clang++ -std=c++17 tests/start-view-test.cpp src/start-view.cpp -o "$OUT/start-view-test"
"$OUT/start-view-test"
"$OUT/meter-test"
LIBCAPTION=$(ls -d .deps/obs-studio-*/deps/libcaption | head -1)
clang -c -I"$LIBCAPTION/caption" "$LIBCAPTION/src/eia608_from_utf8.c" -o "$OUT/eia608_from_utf8.o"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/cc608-test.cpp src/cc608.cpp "$OUT/eia608_from_utf8.o" -o "$OUT/cc608-test"
"$OUT/cc608-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -I"$QT/QtGui.framework/Headers" -F"$OBS" \
	-framework QtCore -framework QtGui -Wl,-rpath,"$OBS" \
	tests/cc-languages-test.cpp src/cc-languages.cpp src/caption-plan.cpp src/cc608.cpp -o "$OUT/cc-languages-test"
"$OUT/cc-languages-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/silence-test.cpp src/silence.cpp -o "$OUT/silence-test"
"$OUT/silence-test"
MOC=$(ls .deps/obs-deps-qt6-*/libexec/moc | head -1)
"$MOC" -I src src/updater.hpp -o "$OUT/moc_updater.cpp"
clang++ -std=c++17 -fPIC -Isrc -I"$INC" -I"$CFG" -F"$QT" -I"$QT/QtCore.framework/Headers" -I"$QT/QtNetwork.framework/Headers" \
	-F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" -Wl,-undefined,dynamic_lookup \
	tests/updater-test.cpp src/updater.cpp "$OUT/moc_updater.cpp" -o "$OUT/updater-test"
"$OUT/updater-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/last-language-test.cpp -o "$OUT/last-language-test"
"$OUT/last-language-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/heard-languages-test.cpp -o "$OUT/heard-languages-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/metadata-test.cpp -o "$OUT/metadata-test"
"$OUT/metadata-test"
"$OUT/heard-languages-test"
"$MOC" -I src src/native-auth.hpp -o "$OUT/moc_native-auth.cpp"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/native-auth-test.cpp src/native-auth.cpp src/workspace.cpp "$OUT/moc_native-auth.cpp" -o "$OUT/native-auth-test"
"$OUT/native-auth-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/connect-url-test.cpp src/connect-url.cpp -o "$OUT/connect-url-test"
"$OUT/connect-url-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/caption-plan-test.cpp src/caption-plan.cpp src/cc608.cpp -o "$OUT/caption-plan-test"
"$OUT/caption-plan-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/captions-strip-test.cpp -o "$OUT/captions-strip-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/language-search-test.cpp -o "$OUT/language-search-test"
"$OUT/language-search-test"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/language-choice-test.cpp -o "$OUT/language-choice-test"
"$OUT/language-choice-test"
"$OUT/captions-strip-test"
clang++ -std=c++17 tests/language-grid-test.cpp src/language-grid.cpp -o "$OUT/language-grid-test"
"$OUT/language-grid-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/viewers-get-test.cpp src/viewers-get.cpp -o "$OUT/viewers-get-test"
"$OUT/viewers-get-test"
clang++ -std=c++17 -fPIC -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/credit-test.cpp src/credit.cpp -o "$OUT/credit-test"
"$OUT/credit-test"
"$MOC" -I src src/caption-track.hpp -o "$OUT/moc_caption-track.cpp"
clang++ -std=c++17 -fPIC -Isrc -F"$QT" -I"$QT/QtCore.framework/Headers" -F"$OBS" -framework QtCore -Wl,-rpath,"$OBS" \
	tests/caption-track-test.cpp src/caption-track.cpp "$OUT/moc_caption-track.cpp" -o "$OUT/caption-track-test"
"$OUT/caption-track-test"

for header in api session vocalstack-output websocket caption-track caption-feeds; do
	"$MOC" -I src "src/$header.hpp" -o "$OUT/session-$header.cpp"
done
clang++ -std=c++17 -fPIC -Isrc -I"$INC" -I"$CFG" -F"$QT" -I"$QT/QtCore.framework/Headers" -I"$QT/QtNetwork.framework/Headers" -F"$OBS" \
	-framework QtCore -framework QtNetwork -framework libobs -Wl,-rpath,"$OBS" tests/session-start-test.cpp src/session.cpp \
	src/caption-track.cpp src/silence.cpp src/cutoff.cpp "$OUT"/session-*.cpp -o "$OUT/session-start-test"
"$OUT/session-start-test"
