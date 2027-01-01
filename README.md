<p align="center">
  <img src="Img/bsdr-logo.png" width="148" alt="BSDR logo">
</p>
<h1 align="center">BSDR</h1>
<p align="center"><strong>A software-defined radio for Android and the Linux terminal</strong></p>
<p align="center">
  <a href="https://github.com/TapYinz/bsdr/releases/download/android-beta66/BSDR-Android-arm64-beta66.apk"><strong>Download Android beta66 ↓</strong></a> ·
  <a href="https://github.com/TapYinz/bsdr/releases/tag/android-beta66">Release notes &amp; checksums</a> ·
  <a href="android/README.md">Android guide</a> ·
  <a href="docs/bsdr-native.txt">Linux guide</a>
</p>

Follow P25 trunked calls with an RTL-SDR. Watch the spectrum, see who's talking in **Now Playing**, and give talkgroups names you recognize. On Android, you can also tune a single frequency and replay recorded calls alongside their events.

<p align="center">
  <a href="Img/screenshots/android/now-landscape.png"><img src="Img/screenshots/android/now-landscape.png" width="81%" alt="BSDR Android in landscape with simulated P25 calls beside the alias list"></a>
  <a href="Img/screenshots/android/now-portrait.png"><img src="Img/screenshots/android/now-portrait.png" width="16.4%" alt="BSDR Android in portrait with simulated calls above the alias list"></a>
</p>
<p align="center"><em>Android beta66 · Simulated traffic · <a href="docs/screenshots.md">Android and Linux screenshots</a></em></p>

## What’s new in Android beta66

**Profiles** now stays beside **Sites** in portrait and landscape, even when Start and Recalibrate appear. **Info** is at the bottom right of the Sites panel.

Tap the receiver once under **Input**. BSDR uses existing USB permission first. If it needs access, it tries to remember that receiver through Magisk. **Approving Magisk grants broad root access.** You can deny it and use Android’s USB prompt instead. See [USB access](android/README.md#usb-access).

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

**Beta status** · The Android interface was tested on a OnePlus 7T running Android 16. [Beta66 checks](android/releases/beta66.json) covered the receiver controls, Sites navigation and selection in both orientations. In-app Magisk approval and live reception remain unverified for this build. TETRA decoding was removed from the Android APK in beta56.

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
