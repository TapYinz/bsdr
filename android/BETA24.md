> Historical instructions. The beta24 APK has been retired. See the [current Android guide](README.md) for the available download.

# BSDR for Android

The Android app uses BSDR's native C++ terminal interface and P25 decoder, with an Android touch canvas, USB-device permission and AAudio output. It does not require Termux, SDRTrunk, Java SDRTrunk, or a remote decoder at runtime.

**Latest downloadable build: [Android beta24](https://github.com/TapYinz/bsdr/releases/tag/android-beta24)** — `0.3.0-android-beta24`, version code 24.

## Download and install

1. Open the [beta24 release](https://github.com/TapYinz/bsdr/releases/tag/android-beta24) and download **BSDR-Android-arm64-beta24.apk**. Download `SHA256SUMS.txt` if you want to check the file.
2. Open the APK on your Android device. If prompted, allow your browser or file manager to install unknown apps, then confirm installation.
3. Open **BSDR**. It starts in **Demo**, which needs no receiver and does not provide live radio audio.

Requirements: **Android 9 or newer (API 28+)**, **64-bit ARM (`arm64-v8a`)**. Live reception additionally needs a supported RTL-SDR USB receiver, a suitable USB host/OTG connection and an antenna. Actual device validation used a **OnePlus 7T / HD1901 running Android 16**; compatibility with other devices is not yet established.

This is a **development prerelease**, signed with the existing BSDR development certificate and built with debugging enabled. It is not a production-signed or Play Store release. Installing over an existing build requires a compatible signing certificate; back up profiles before uninstalling any earlier installation.

APK SHA-256:

```text
cba36df5d41841bd8fc530fe3628237f7fcdb6c7002463c1cdc331c18cef1ff5
```

## First use

- **Demo:** explore the interface with simulated spectrum and activity. Demo and USB settings are separate.
- **Input:** open the Input picker, connect a receiver, and use Refresh if needed. Select the supported USB device and grant Android's USB permission prompt. The receiver opens stopped.
- **Profiles:** choose or create a profile, add its sites and control-frequency candidates, then enable the desired talkgroups on Aliases. New listening choices default to muted.
- **Start/Stop:** use the receiver's main button, or Space on a hardware keyboard where that control is focused. Selecting a device or profile does not start reception.
- **Audio Test:** available in Settings. It checks output separately from live radio decoding. Hearing a test tone does not establish radio reception.
- Keep BSDR in the foreground while receiving. Background-service operation is not included in this beta.

## Touch controls and screens

Portrait and landscape are supported. Panel 1 contains the spectrum and opens Input, Settings and profile editors. Panel 2 combines Now Playing, Aliases and Events, with Filter/Sort/Hold in its header.

- Swipe the lower panel horizontally to change its page; scroll lists vertically.
- Drag horizontally on the spectrum to adjust volume. Tap the volume/mute control to toggle mute.
- Receiver setting fields support vertical adjustment. Manual sample-rate choices are available while stopped; the running display reports the detected capture rate.
- Profile editing offers an embedded keyboard when no hardware alphabetic keyboard is connected.
- **Recording:** open **Input**, then **hold its Rec row** to start recording. A short tap cannot start it. Release continues recording; tap Rec to stop. Recording remains active when the menu closes or refreshes. There is no separate Rec button in the dashboard header in beta24.
- Hardware keyboards retain BSDR's established controls; F1–F8 are not assigned by the app.

## Validation and limits

The saved beta24 checks cover portrait/landscape layout, recording hold-to-start/tap-to-stop, recording persistence across menu close/reopen/Refresh, unchanged panel geometry, installation checksum and preservation of profiles/preferences. Earlier native checks covered core self-tests and decoding recorded P25 IQ with audio disabled.

**Live RTL-SDR reception and clear over-air voice at manually selected sample rates remain unverified for this Android build.** Simulation and recorded-IQ checks are not proof of live RF performance. Encrypted traffic does not provide clear voice. The Android app uses the single-carrier receiver; Linux's experimental parallel multi-frequency mode is not enabled.

A compact release record is in [releases/beta24.json](releases/beta24.json). The release includes the APK, its build-workspace source snapshot, decoder/dependency sources and checksums. Signing keys, personal app data and recorded-IQ fixtures are not included.

## Source and building

- [java/](java/), [native/](native/), [res/](res/) and [assets/](assets/) contain the Android wrapper and resources.
- [shared-beta/](shared-beta/) is the beta24 build-workspace snapshot of shared BSDR code. `prepare_sources.py` prefers it over the repository's terminal `beta/` directory. This keeps the published Android build paired with its own shared sources.
- `prepare_sources.py` stages equivalent C++17 spellings; `patch_decoder.py` applies the Android-only capture-rate patch.
- `build-deps-7t.sh`, `build-native-7t.sh` and `package.py` describe the existing build procedure.

See [BUILDING.md](BUILDING.md) before building. The retained build scripts assume the established ARM64 cross-toolchain workspace on the development 7T; they are not a clean-machine Gradle/NDK bootstrap. The original build-workspace snapshot is also attached to the release. Device test helpers are under [tests/](tests/); historical development and validation notes are preserved in [DEVELOPMENT.md](DEVELOPMENT.md).

## Licensing

See [../LICENSING.md](../LICENSING.md), the repository's retained [upstream records](../legal/upstream/README.md), and [BUILDING.md](BUILDING.md) for source/dependency delivery. Existing upstream redistribution and compatibility findings remain open; this development prerelease does not assert that those findings have been resolved. All included components retain their own notices and terms.
