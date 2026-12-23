# VocalStack for OBS Studio

[![Push](https://github.com/vocalstack/obs-plugin/actions/workflows/push.yaml/badge.svg)](https://github.com/vocalstack/obs-plugin/actions/workflows/push.yaml) [![Notarized](https://github.com/vocalstack/obs-plugin/actions/workflows/notarized.yml/badge.svg)](https://github.com/vocalstack/obs-plugin/actions/workflows/notarized.yml)

Caption your OBS stream live with [VocalStack](https://vocalstack.com/obs-studio-transcription-plugin/). Your
viewers get live captions and translations three ways: on your video, behind the CC button of their player, or at
a link they open in their own language. You see them over OBS's preview too.

Read more about the [VocalStack live transcription plugin for OBS Studio](https://vocalstack.com/obs-studio-transcription-plugin/) on the [VocalStack website](https://vocalstack.com/).

- A **VocalStack dock** in OBS, also reached from **Tools → VocalStack**: sign in or create an account
  right there (or use an API key), pick a broadcast, and set the spoken language or leave it on Auto
  detect. **Detect speakers**, the transcript's name and a lock against deletion are set from the dock
  too; each session gets an AI title and summary in VocalStack. The dock's header shows the **workspace**
  the plugin works in; its menu switches between the workspaces signed in to on this computer, adds
  another and signs out.
- **Start captions** from the dock or a hotkey, or let them start and stop with OBS's own streaming or
  recording (**Start with stream or recording**, on by default). OBS lists three hotkeys under Settings →
  Hotkeys: *VocalStack: Start captions*, *VocalStack: Stop captions* and *VocalStack: Start/Stop captions*.
  Each session asks for the longest length your plan allows.
- **What viewers get**: a line under Start says which of the three ways are on, such as *Viewers will get:
  on video · closed captions (English) · viewer link (3 languages)*, and *Viewers get: …* once captions
  run. With none on it says *Viewers get no captions yet.* and offers a link for each way. While captions
  run, **Transcript ↗** on the same line opens the live transcript in a dock of its own, *VocalStack
  Transcript*, which you can float and move to another monitor.
- **Credit**: before you start, the dock says when your workspace's credit covers less than a full session
  (*Your credit covers about 1 h 20 min of captions.*) or is not enough to start. While captions run it
  warns ten minutes before they would stop for it (*Captions stop in about 9 min*) and again in the last
  minute. After a stop it says why (*Captions stopped: your credit ran out.*) and that the transcript is
  saved, with a button that opens the page in VocalStack where you add credit.
- The plugin sends one of OBS's audio tracks (or audio and video) to VocalStack over its own connection,
  apart from OBS's own stream. Transcripts are saved in your VocalStack account; the dock opens them in
  VocalStack, copies a transcript link, and copies the broadcast's link.
- **Updates install themselves**: when a newer release is out and no captions run, the plugin installs it
  (macOS: the same signed package, into your Library; Linux: the .deb, after the desktop's password
  prompt; Windows: the zip, copied in when OBS quits) and asks for an OBS restart. On macOS and Linux a
  **Restart OBS** button does it: OBS quits as from its own menu and starts again (not while streaming,
  recording, the replay buffer, the virtual camera or captions are running). Turn that off under
  Settings → Updates and an **Update now** button appears instead. A version a minor behind is marked
  old; one a major behind no longer starts.
- **On video** (the dock's Captions strip): **Add to scene** puts the *VocalStack Captions* source in your
  scene, so captions are drawn into your picture, in the stream and in recordings (open captions). A new
  source is sized to your canvas: two thirds of its width (nine tenths on a square or upright canvas),
  with letters to match, at the bottom centre. **Style…** opens its font, colours, width and lines.
  **Translate to** sets their language; a session has at most ten languages, and captions fall back to
  the spoken language when VocalStack refuses a translation.
- **Closed captions (CC)** (the dock's Output panel, off by default): CEA-608 closed captions in OBS's own
  stream, spoken or translated, which viewers turn on with the CC button of their player. On YouTube, set
  Closed captions to Embedded 608/708 in the stream settings. The stream only, not recordings; CEA-608
  only carries Latin letters, so languages in other scripts can't be chosen, and the dock says when
  letters are dropped.
- **Viewer link** (the dock's Output panel): a page viewers open from a link or QR code, on any phone or
  browser, where each picks one of up to ten languages. A broadcast's link stays the same every stream;
  without a broadcast, each stream gets a link of its own. For a broadcast's link the dock shows how many
  have it open while captions run (*12 on the link now*), and **Add QR code to scene** puts its QR code
  in your scene (**Add QR code to Program** in Studio mode, where it shows at once).
- **My preview**: captions over OBS's preview, for you alone. They follow corrections made in the
  dashboard and are never in the stream or recordings.
- **Audio track** (the dock's Input panel, under Audio → Change): send one of OBS's six audio tracks, such
  as a microphone-only track, so game audio and music stay out of the transcript.
- **Scene sources**: *VocalStack Captions* (live captions in any language, styled as you like, with speaker
  names and **Hide after silence**: how long a caption stays after the last words, 0 to 15 seconds, 8 by
  default; 0 keeps it until the next one) and *VocalStack Broadcast Link* (a QR code of the broadcast's
  viewer link, and how many are listening). Unlike My preview, these go into the stream and recordings.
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
and QtCore, against OBS's own libraries: the scene check behind the dock's Captions strip, the captions
source's settings, the dock's settings and the logic behind its rows.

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
