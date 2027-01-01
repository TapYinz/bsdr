# BSDR for Android

[Download Android beta67](https://github.com/TapYinz/bsdr/releases/tag/android-beta67) and select **BSDR-Android-arm64-beta67.apk**. The release includes checksums, the project snapshot, and the decoder sources.

This development prerelease runs on Android 9 or newer (API 28+) on 64-bit ARM devices. The app uses the existing development certificate with debugging disabled. Install over a compatible earlier build to preserve settings. Back up your profiles before uninstalling.

Stop recording and reception before opening **Input → Playback**. It lists recordings in panel 2, newest first. Tap a recording to open the player. Back returns to the selected row. Tuning, bookmarks and exit confirmation also use panel 2. Android handles USB permissions and the export file picker.

<p align="center">
  <a href="../Img/screenshots/android/now-landscape.png"><img src="../Img/screenshots/android/now-landscape.png" width="81%" alt="BSDR Android in landscape with simulated P25 calls beside the alias list"></a>
  <a href="../Img/screenshots/android/now-portrait.png"><img src="../Img/screenshots/android/now-portrait.png" width="16.4%" alt="BSDR Android in portrait with simulated calls above the alias list"></a>
</p>
<p align="center"><em>Android beta66 · Simulated traffic · <a href="../docs/screenshots.md">Android and Linux screenshots</a></em></p>

## USB access

Select the RTL-SDR under **Input**. If Android already allows access, BSDR connects immediately. Otherwise, the installed app tries to save access for this receiver through the system’s root manager. **Magisk approval gives BSDR broad root access.** The helper uses it to ask Android to remember the receiver. The root manager can retain its own approval independently of Android’s USB grant.

Root is optional. Deny the request to use the ordinary Android USB dialog. BSDR also falls back to this dialog on unrooted phones and unsupported systems. After a failed root attempt, BSDR skips further attempts for the rest of that app process.

## Start listening

1. Connect a supported RTL-SDR and antenna. Tap **Input** to refresh the device list, choose the receiver, and grant USB permission if asked.
2. Tap **Sites** in the **Now Playing** header. To change systems, open **Profiles**, swipe to highlight a profile and tap to confirm it. In both orientations, **Profiles** is beside the **Sites** title and **Info** is at the bottom right.
3. Under **Sites by name**, swipe to highlight a site. Tap the list or details to confirm the highlighted site and return to **Now Playing**. Even a tap on a different row confirms the highlight. The receiver uses a saved control channel or scans candidates. Recalibrate uses the highlighted site and resumes decoding on Now Playing. Retuning may briefly interrupt audio. If a scan cannot verify a control, BSDR uses the saved or configured frequency when available, otherwise it temporarily tunes the first candidate. Offline, the app saves your choice.
4. Tap **[Muted]** or **[Unmuted]** in Aliases to change listening preferences. Swipe vertically on the spectrum for volume. The gear opens Settings for gain, squelch, text size lock, and Demo visibility.

For simulated calls without a receiver, select **Sites → Profiles → Demo / simulated**. If it is hidden, enable **Show Demo profile** in Settings. Use **Input → Single** for AM, FM, or NFM. Hold **Rec** to start a session and tap it to stop. In landscape, **Input** and **Rec** retain their full touch areas around the smaller icons.

- [Single-frequency tuning and bookmarks](SINGLE.md)
- [Recording and synchronized playback](RECORDING.md)
- [Build instructions](BUILDING.md)
- [Package identity and verification](releases/beta67.json)
- [Licensing and outstanding issues](../LICENSING.md)

Beta67 passed packaging and installation checks. Runtime and live radio checks are pending. See the [historical beta24 guide](BETA24.md) for the earlier interface.
