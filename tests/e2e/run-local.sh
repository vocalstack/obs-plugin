#!/bin/sh
# The end-to-end test on this Mac (tests/e2e/run.py), against the OBS Studio
# in /Applications and a plugin bundle you built.
#
#   tests/e2e/run-local.sh <vocalstack-obs.plugin> [work folder [scenario ...]]
#
# OBS is started as a second copy, once for each scenario, with a home folder
# of its own under the work folder (CFFIXED_USER_HOME), so your OBS settings,
# scenes and the plugin's own sign-in in ~/Library/Application Support/obs-studio
# are neither read nor changed, and only this computer is reachable from it.
# Its window does show while the test runs (a minute or two). Needs ffmpeg and
# python3. With scenarios named (see run.py), only those run.
#
# It will not start while OBS is already running, so a stream or recording in
# progress is never disturbed: quit OBS first, or set E2E_BESIDE_RUNNING_OBS=1
# to run beside it anyway.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OBS_APP=${OBS_APP:-/Applications/OBS.app}
if [ -z "$1" ] || [ ! -d "$1" ]; then
	echo "usage: $0 <vocalstack-obs.plugin> [work folder [scenario ...]]" >&2
	echo "  e.g. $0 build_macos/RelWithDebInfo/vocalstack-obs.plugin" >&2
	exit 2
fi
if [ ! -x "$OBS_APP/Contents/MacOS/OBS" ]; then
	echo "$0: no OBS Studio at $OBS_APP (set OBS_APP)" >&2
	exit 2
fi
for tool in ffmpeg python3; do
	command -v "$tool" >/dev/null 2>&1 || {
		echo "$0: $tool is needed and was not found" >&2
		exit 2
	}
done
if pgrep -x OBS >/dev/null 2>&1 && [ -z "$E2E_BESIDE_RUNNING_OBS" ]; then
	echo "$0: OBS is running. Quit it first, or set E2E_BESIDE_RUNNING_OBS=1 to run a second copy beside it." >&2
	exit 2
fi
# A copy of the plugin installed for every user of this Mac would load beside
# the one under test.
if [ -d "/Library/Application Support/obs-studio/plugins/vocalstack-obs.plugin" ]; then
	echo "$0: /Library/Application Support/obs-studio/plugins/vocalstack-obs.plugin would load too; move it away first" >&2
	exit 2
fi
BUNDLE=$1
WORK=${2:-$(mktemp -d "${TMPDIR:-/tmp}/vocalstack-obs-e2e.XXXXXX")}
mkdir -p "$WORK"
shift
[ $# -gt 0 ] && shift
exec python3 "$HERE/run.py" --obs "$OBS_APP/Contents/MacOS/OBS" --plugin-bundle "$BUNDLE" --work "$WORK" "$@"
