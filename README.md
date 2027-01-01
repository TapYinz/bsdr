<p align="center">
  <img src="Img/bsdr-logo.png" width="148" alt="BSDR logo">
</p>
<h1 align="center">BSDR</h1>
<p align="center"><strong>A software-defined radio for Android and the Linux terminal</strong></p>
<p align="center">
  <a href="https://github.com/TapYinz/bsdr/releases/download/android-beta61/BSDR-Android-arm64-beta61.apk"><strong>Download Android beta61 ↓</strong></a> ·
  <a href="https://github.com/TapYinz/bsdr/releases/tag/android-beta61">Release notes &amp; checksums</a> ·
  <a href="android/README.md">Android guide</a> ·
  <a href="docs/bsdr-native.txt">Linux guide</a>
</p>

Follow P25 trunked calls with an RTL-SDR. Watch the spectrum, see who's talking in **Now Playing**, and give talkgroups names you recognize. On Android, you can also tune a single frequency and replay recorded calls alongside their events.

[![BSDR Linux terminal showing the spectrum and simulated P25 calls in Now Playing](Img/screenshots/02-now-playing.png)](docs/screenshots.md)

<p align="center"><em>Linux terminal · Simulated traffic · <a href="docs/screenshots.md">Explore all 10 screens</a></em></p>

## What’s new in Android beta61

Since [beta57](https://github.com/TapYinz/bsdr/releases/tag/android-beta57), **Sites** has moved to the **Now Playing** header. Open it to return to your saved site or choose **Profiles** to switch systems. Swipe to move the highlight. Tapping anywhere in the list confirms the highlighted site, even if you tap a different row.

In landscape, **Input** and **Rec** look smaller but keep their full touch areas. Panel borders now join continuously in portrait and landscape.

## Try it without a radio

| Platform | What you need | Start the demo |
| --- | --- | --- |
| [Android](android/README.md) | Android 9+ on 64-bit ARM | Install the APK and open **Sites → Profiles → Demo**. If hidden, enable **Show Demo profile** in Settings. |
| [Linux](docs/bsdr-native.txt) | An installed BSDR terminal receiver | Run `bsdr --demo` in a terminal. |

Demo simulates call activity without live reception. Android Demo has no voice audio.

## Listen on Android

1. Connect an RTL-SDR and antenna. Open **Input**, select the receiver and allow USB access.
2. From **Now Playing**, tap **Sites → Profiles** and choose a system. Swipe to highlight a site, then tap the list to start listening.
3. In **Aliases**, tap **[Muted]** or **[Unmuted]** to change which talkgroups you hear. Swipe up or down on the spectrum to adjust volume.

| To do this | Use these controls |
| --- | --- |
| [Tune one frequency](android/SINGLE.md) | Choose **Input → Single**, select the receiver, pick AM, FM or NFM and enter a frequency. Tap **Enter Start**. Save favorites as bookmarks. |
| [Record a session](android/RECORDING.md) | Hold **Rec** until the dot turns red. Tap again to save the WAV audio and matching `.bsdr` timeline. |
| [Replay a call](android/RECORDING.md) | Stop recording and reception, choose **Input → Playback** and tap a recording. Press **Play** or tap an event to jump to it. **Back** returns to the list. |

**Beta status** · The Android interface was tested on a OnePlus 7T running Android 16. [Beta61 checks](android/releases/beta61.json) covered offline Sites navigation and panel borders in portrait and landscape. Live reception was not retested for this build. TETRA decoding was removed from the Android APK in beta56.

## Build and configure

| Platform | Source | Documentation |
| --- | --- | --- |
| Android | [App and native bridge](android/) | [Build from source](android/BUILDING.md) · [Installation](android/README.md) |
| Linux | [Terminal receiver](beta/) | [Dependencies and runtime](docs/bsdr-native.txt) · [Manual profiles](docs/manual-profiles.txt) |

The Linux receiver was developed on a OnePlus 6T running Kali Linux on ARM64. Once the [pinned decoder sources](docs/bsdr-native.txt) and build dependencies are in place, run these commands from the repository root.

```sh
beta/native/build.sh
~/.local/bin/bsdr --demo
```

<details>
<summary>Refresh the Linux desktop launcher</summary>

Run `python3 beta/native/install_desktop.py` from the repository root. The launcher uses Foot with the `bsdr` app ID when available and falls back to the desktop's default terminal.

</details>

## Feedback

[Report a bug](https://github.com/TapYinz/bsdr/issues/new?template=bug_report.md) or [suggest a feature](https://github.com/TapYinz/bsdr/issues/new?template=feature_request.md). Include your BSDR version, device, receiver model and whether the issue also occurs in Demo.

## License and credits

BSDR builds on [btop](BTOP.md) and uses DSD-neo and mbelib-neo. BSDR's native application is [GPL-3.0-or-later](LICENSE). Inherited files and third-party components retain their own terms. Review the [licensing notes and unresolved redistribution issues](LICENSING.md) before sharing builds or source archives.
