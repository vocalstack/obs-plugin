#!/bin/sh
# The end-to-end test on Linux (tests/e2e/run.py): OBS Studio under a virtual
# display, drawing without a graphics card, with the plugin given.
#
#   tests/e2e/run-linux.sh <vocalstack-obs.so, or a folder it is under> [work folder [scenario ...]]
#
# Needs: obs (OBS Studio 30 or later, with obs-websocket), xvfb-run, ffmpeg,
# python3, and the DejaVu fonts. The results (OBS's log, the fake VocalStack's
# log, pictures, the streams received) are left in <work folder>/out/<scenario>.
# With scenarios named (see run.py), only those run.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
if [ -z "$1" ]; then
	echo "usage: $0 <vocalstack-obs.so, or a folder it is under> [work folder [scenario ...]]" >&2
	exit 2
fi
PLUGIN=$1
if [ -d "$PLUGIN" ]; then
	PLUGIN=$(find "$PLUGIN" -name 'vocalstack-obs.so' -type f | head -1)
fi
if [ ! -f "$PLUGIN" ]; then
	echo "$0: no vocalstack-obs.so at $1 (build the plugin first)" >&2
	exit 2
fi
for tool in obs xvfb-run ffmpeg python3; do
	command -v "$tool" >/dev/null 2>&1 || {
		echo "$0: $tool is needed and was not found" >&2
		exit 2
	}
done
WORK=${2:-$(mktemp -d "${TMPDIR:-/tmp}/vocalstack-obs-e2e.XXXXXX")}
mkdir -p "$WORK"
shift
[ $# -gt 0 ] && shift
exec xvfb-run -a -s "-screen 0 1280x800x24" \
	python3 "$HERE/run.py" --plugin-binary "$PLUGIN" --plugin-data "$ROOT/data" --work "$WORK" "$@"
