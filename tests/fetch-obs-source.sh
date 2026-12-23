#!/bin/sh
# Puts the two parts of OBS Studio's source the tests use under .deps/, where
# they look for them:
#   deps/libcaption        the CEA-608 encoder OBS carries, which
#                          tests/cc608-test.cpp checks the plugin's table against
#   frontend/forms/fonts   Open Sans, the typeface of OBS's own window, which
#                          the dock test draws the dock in on every computer
# from the OBS Studio sources buildspec.json names, checked against the
# SHA-256 it gives. For Linux, where the plugin is built against the
# distribution's OBS and no OBS source tree is unpacked; on macOS the plugin's
# own build has put them there already, and this does nothing.
set -e
cd "$(dirname "$0")/.."
if ls -d .deps/obs-studio-*/deps/libcaption >/dev/null 2>&1 && ls .deps/obs-studio-*/frontend/forms/fonts/OpenSans-Regular.ttf >/dev/null 2>&1; then
	exit 0
fi
spec() {
	python3 -c 'import json, sys
node = json.load(open("buildspec.json"))["dependencies"]["obs-studio"]
for key in sys.argv[1:]:
    node = node[key]
print(node)' "$@"
}
VERSION=$(spec version)
URL=$(spec baseUrl)/$VERSION.tar.gz
WANT=$(spec hashes macos)
mkdir -p .deps
TARBALL=.deps/$VERSION.tar.gz
if [ ! -f "$TARBALL" ]; then
	curl --fail --silent --show-error --location --retry 3 -o "$TARBALL.part" "$URL"
	mv "$TARBALL.part" "$TARBALL"
fi
if command -v sha256sum >/dev/null 2>&1; then
	GOT=$(sha256sum "$TARBALL" | cut -d ' ' -f 1)
else
	GOT=$(shasum -a 256 "$TARBALL" | cut -d ' ' -f 1)
fi
if [ "$GOT" != "$WANT" ]; then
	echo "tests/fetch-obs-source.sh: $TARBALL is $GOT, buildspec.json says $WANT" >&2
	rm -f "$TARBALL"
	exit 1
fi
tar -xzf "$TARBALL" -C .deps "obs-studio-$VERSION/deps/libcaption" "obs-studio-$VERSION/frontend/forms/fonts"
ls -d ".deps/obs-studio-$VERSION/deps/libcaption" ".deps/obs-studio-$VERSION/frontend/forms/fonts"
