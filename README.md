# VocalStack for OBS Studio

[![Push](https://github.com/vocalstack/obs-plugin/actions/workflows/push.yaml/badge.svg)](https://github.com/vocalstack/obs-plugin/actions/workflows/push.yaml) [![Notarized](https://github.com/vocalstack/obs-plugin/actions/workflows/notarized.yml/badge.svg)](https://github.com/vocalstack/obs-plugin/actions/workflows/notarized.yml)

Caption your OBS stream live with [VocalStack](https://vocalstack.com/obs-studio-transcription-plugin/). Your
viewers get live captions and translations three ways: on your video, behind the CC button of their player, or at
a link they open in their own language.

Read more about the [VocalStack live transcription plugin for OBS Studio](https://vocalstack.com/obs-studio-transcription-plugin/) on the [VocalStack website](https://vocalstack.com/).

- A **VocalStack dock** in OBS, also reached from **Tools → VocalStack**: sign in or create an account right
  there (or use an API key), pick a broadcast, and choose the **spoken language**: *One language* (the one
  it starts on), or *Auto detect* where people speak several. **Detect speakers**, the transcript's name and
  a lock against deletion are set from the dock too; each session gets an AI title and summary in
  VocalStack. The dock's header shows the **workspace** the plugin works in; its menu switches between the
  workspaces signed in to on this computer, adds another and signs out.
- **In your language**: the dock, the captions sources and the hotkeys are in the language OBS is set to,
  in every language of the [website](https://vocalstack.com) that OBS offers; English otherwise.
- **Start captions** from the dock or a hotkey, or let them start and stop with OBS's own streaming or
  recording (**Start with stream or recording**, on by default). On a new install nothing starts by
  itself until you have started captions by hand once: the switch appears then, and from the next
  stream or recording on captions follow OBS. OBS lists three hotkeys under Settings →
  Hotkeys: *VocalStack: Start captions*, *VocalStack: Stop captions* and *VocalStack: Start/Stop captions*.
  Each session asks for the longest length your plan allows.
- **Output**: the dock's Output panel lists the places captions go, one row each with a switch: **On
  video**, **Closed captions** and **Viewer link**. Under the name of the first two is
  **Translate**: *Off* sends the captions as spoken, or pick a language. The viewer link needs none:
  viewers pick their own on its page. While a row is off its options are
  greyed out in their place, so a switch never moves anything. Each row is set by itself: turning one on
  or off, or changing its language, never changes another.
- **Live transcript**: the running transcript in large type, in a dock of its own, *VocalStack Transcript*
  (OBS's Docks menu). **Pop out ↗** floats it, to move to another monitor.
- **Credit**: before you start, the dock says when your workspace's credit covers less than a full session
  (*Your credit covers about 1 h 20 min of captions.*) or is not enough to start. While captions run it
  warns ten minutes before they would stop for it (*Captions stop in about 9 min*) and again in the last
  minute. After a stop it says why (*Captions stopped: your credit ran out.*) and that the transcript is
  saved, with a button that opens the page in VocalStack where you add credit.
- The plugin sends one of OBS's audio tracks (or audio and video) to VocalStack over its own connection,
  apart from OBS's own stream. Transcripts are saved in your VocalStack account; the dock opens them in
  VocalStack, and makes and copies the links it is read and its video is watched at.
- **Updates install themselves**: when a newer release is out and no captions run, the plugin installs it
  (macOS: the same signed package, into your Library; Linux: the .deb, after the desktop's password
  prompt; Windows: the zip, copied in when OBS quits) and asks for an OBS restart. On macOS and Linux a
  **Restart OBS** button does it: OBS quits as from its own menu and starts again (not while streaming,
  recording, the replay buffer, the virtual camera or captions are running). Turn that off under
  Settings → Updates and an **Update now** button appears instead. A version a minor behind is marked
  old; one a major behind no longer starts.
- **On video**: turning it on puts the *VocalStack Captions* source in your scene (in Studio mode, on the
  Program scene), so captions are drawn into your picture, in the stream and in recordings (open
  captions). A new source is sized to your canvas: two thirds of its width (nine tenths on a square or
  upright canvas), with letters to match, at the bottom centre. Turning it off hides the source in that
  scene and keeps its place and its look; turning it on again shows what it hid. The switch follows what
  viewers see, so it also shows what you add, hide or remove in OBS itself (in Studio mode with Duplicate
  scene, by the scene on air). **Style** opens its font, colours, width and lines; **Sample** shows a
  sample caption for a minute, to place the box (never while OBS streams, records or runs its virtual camera). A session has at most ten languages, and captions fall
  back to the spoken language when VocalStack refuses a translation.
- **The first Start of a new install** turns On video on by itself once captions run, so the first
  captions are there to see. Only a Start by hand does this (the
  button or a hotkey), never captions that started with OBS's stream or recording. It happens once,
  and only when closed captions are off and no viewer link or broadcast is chosen; the plugin never
  adds the source again after you remove it.
- **Closed captions (CC)** (off by default): CEA-608 closed captions in OBS's own stream, spoken or
  translated into one language, which viewers turn on with the CC button of their player. On YouTube,
  set Closed captions to Embedded 608/708 in the stream settings. The stream only, not recordings;
  CEA-608 only carries Latin letters, so languages in other scripts can't be chosen, and a mark at the end
  of the row says when closed captions can't show the language spoken or drop some of its letters (or that
  YouTube needs that setting). A letter closed captions don't have goes out as the nearest one they do: Polish
  ń as n, Danish æ as ae. With Auto detect, a
  caption in a language they can't show is left out and the next one they can show goes out as usual.
  Turned off and on again, they carry the language they had.
- **Viewer link**: a page viewers open from a link or QR code, on any phone or browser, where each picks
  their own language. Turning it on asks for nothing. Which link it is follows the Broadcast panel: a chosen broadcast's link, the same
  every stream, or with *No broadcast* links of its own for each stream, made when captions start. The
  addresses are always in the row: **Broadcast** (`live.vocalstack.com/…`), and this stream's
  **Transcript** (`share.vocalstack.com/…`) and **Video** (`video.vocalstack.com/…`, where the video is sent
  too). A click on an address opens it, the clipboard beside it copies it. With a broadcast chosen, a **+**
  makes the stream's own two while captions run; they open for anyone who has them, a private broadcast's
  too. For a broadcast's link the dock shows how many have it open, and the button beside that count puts its
  QR code in your scene (in Studio mode in the Program scene, where it shows at once).
- **Audio track** (the dock's Input panel, under Audio → Change): send one of OBS's six audio tracks, such
  as a microphone-only track, so game audio and music stay out of the transcript.
- **Scene sources**: *VocalStack Captions* (live captions in any language, styled as you like, with speaker
  names and **Hide after silence**: how long a caption stays after the last words, 0 to 15 seconds, 8 by
  default; 0 keeps it until the next one) and *VocalStack Broadcast Link* (a QR code of the broadcast's
  viewer link, and how many are listening). Both go into the stream and recordings.
- **Subtitles beside recordings** (Settings → Recordings): when an OBS recording stops, `<recording>.srt` (and
  `.vtt`, and a translated `<recording>.<lang>.srt` if chosen) is saved next to it, timed to the recording.
- **Copy for YouTube**: the last transcript's title, summary and chapters, ready for a video description.

## Download

Get the installer for your system from the [latest release](https://github.com/vocalstack/obs-plugin/releases/latest):

| System | File |
|---|---|
| Windows 10/11 (x64) | [vocalstack-obs-windows-x64.zip](https://github.com/vocalstack/obs-plugin/releases/latest/download/vocalstack-obs-windows-x64.zip) |
| macOS 12+ (Apple silicon and Intel) | [vocalstack-obs-macos.pkg](https://github.com/vocalstack/obs-plugin/releases/latest/download/vocalstack-obs-macos.pkg) |
| Ubuntu 24.04+ (x86_64) | [vocalstack-obs-linux-x86_64.deb](https://github.com/vocalstack/obs-plugin/releases/latest/download/vocalstack-obs-linux-x86_64.deb) |

Needs OBS Studio 31 or later.

- **Windows:** close OBS, press Windows + R, type `%ProgramData%\obs-studio\plugins` and press Enter (if it doesn't exist, create the folders `obs-studio\plugins` in `%ProgramData%`). Open the zip and drag its `vocalstack-obs` folder into `plugins`; Windows may ask for administrator permission. Start OBS.
- **macOS:** open the `.pkg` and follow the installer. Restart OBS.
- **Linux:** `sudo apt install ./vocalstack-obs-linux-x86_64.deb`, then restart OBS.

Then open **Tools → VocalStack** (or **Docks → VocalStack**) if the dock is not showing. Sign in or create an account right there (or choose **Continue in your browser** for Google or company sign-in).

## Build

Built from [obs-plugintemplate](https://github.com/obsproject/obs-plugintemplate); GitHub Actions builds every
push for Windows, macOS and Linux.

```sh
# macOS (Homebrew's xattr lacks -r, which the template's configure needs)
PATH=/usr/bin:$PATH cmake --preset macos
PATH=/usr/bin:$PATH cmake --build build_macos --config RelWithDebInfo
cp -R build_macos/RelWithDebInfo/vocalstack-obs.plugin \
  ~/Library/Application\ Support/obs-studio/plugins/
```

`VOCALSTACK_API` and `VOCALSTACK_APP` point the plugin at another VocalStack environment.

`tests/run.sh` (macOS, with OBS Studio in `/Applications`) builds and runs the tests that need only libobs
and QtCore, against OBS's own libraries: the scene check behind On video's switch, the captions
source's settings, the dock's settings and the logic behind its rows.

The interface is written in English in `src/` (`tr("…")`, and `counted("1 hour", "%n hours", n)` for a
number) and translated in `data/translations/<OBS locale>.json`, by that English text; the few words OBS
asks for itself are in `data/locale/<OBS locale>.ini`. After adding or changing a string, run
`tests/translations/check.py --sync`, write the note for translators it asks for in
`tests/translations/english.json`, and translate it: until then it shows in English. `tests/run.sh` checks
the files against the source, and `DOCK_TEST_LANGUAGES=pl-PL tests/dock/run.sh` draws the dock in a
language and says what does not fit.

## Releasing

As VocalStack for Mac: bump `VERSION`, commit, tag the same version (`1.2.3`, no `v`) and push. CI
checks that the tag equals `VERSION`, builds Windows, macOS and Linux, publishes the GitHub release and
moves the `latest` release, whose download links never change
(`https://github.com/vocalstack/obs-plugin/releases/download/latest/vocalstack-obs-macos.pkg`, and so
on). The website's download links are updated by its own deploy.

The macOS build of a release is signed with the Developer ID (ETANOVA ENTERPRISE SOLUTIONS LIMITED, team
P94964SJFA; hardened runtime, secure timestamp) and the installer is signed, notarized by Apple and
stapled, with the same certificates and App Store Connect notary key as the Mac app, from the repository
secrets `DEVELOPER_ID_P12`, `DEVELOPER_ID_P12_PASSWORD`, `NOTARY_KEY_P8`, `NOTARY_KEY_ID` and
`NOTARY_ISSUER_ID`. The installer package also needs a **Developer ID Installer** certificate: in the
same `.p12`, or in `DEVELOPER_ID_INSTALLER_P12` (password `DEVELOPER_ID_INSTALLER_P12_PASSWORD`). A
release without them fails rather than ship unsigned; other builds are signed ad hoc.

## Privacy

The plugin sends nothing until you sign in. When you start captions it sends the OBS audio track you chose (or
audio and video, if you choose) to VocalStack, and nowhere else, to transcribe it into your VocalStack account;
see the [VocalStack Privacy Policy](https://vocalstack.com/privacy/). While signed in it also asks VocalStack
who the key is, the plan's limits, your broadcasts and languages, and follows the transcription's own event
feed while live. Signing out stops it and removes the plugin's stream key. Once you are signed in, it also asks GitHub every six hours whether a newer
release of the plugin is out, and downloads it from there to install it; those requests carry only the
plugin's version.

## Licence

GPLv2 or later, as OBS Studio. See [LICENSE](LICENSE).
