# BSDR for Android

[Download Android beta61](https://github.com/TapYinz/bsdr/releases/tag/android-beta61) and select **BSDR-Android-arm64-beta61.apk**. The release includes checksums, the project snapshot, and the decoder sources.

This development prerelease runs on Android 9 or newer (API 28+) on 64-bit ARM devices. The app uses the existing development certificate with debugging disabled. Install over a compatible earlier build to preserve settings. Back up your profiles before uninstalling.

Stop recording and reception before opening **Input → Playback**. It lists recordings in panel 2, newest first. Tap a recording to open the player. Back returns to the selected row. Tuning, bookmarks and exit confirmation also use panel 2. Android handles USB permissions and the export file picker.

## Start listening

1. Connect a supported RTL-SDR and antenna. Tap **Input** to refresh the device list, choose the receiver, and grant USB permission if asked.
2. Tap **Sites** in the **Now Playing** header. To change systems, open **Profiles**, swipe to highlight a profile and tap to confirm it.
3. Under **Sites by name**, swipe to highlight a site. Tap the list or details to confirm the highlighted site and return to **Now Playing**. Even a tap on a different row confirms the highlight. The receiver uses a saved control channel or scans candidates. Offline, the app saves your choice.
4. Tap **[Muted]** or **[Unmuted]** in Aliases to change listening preferences. Swipe vertically on the spectrum for volume. The gear opens Settings for gain, squelch, text size lock, and Demo visibility.

For simulated calls without a receiver, select **Sites → Profiles → Demo / simulated**. If it is hidden, enable **Show Demo profile** in Settings. Use **Input → Single** for AM, FM, or NFM. Hold **Rec** to start a session and tap it to stop. In landscape, **Input** and **Rec** retain their full touch areas around the smaller icons.

- [Single-frequency tuning and bookmarks](SINGLE.md)
- [Recording and synchronized playback](RECORDING.md)
- [Build instructions](BUILDING.md)
- [Package identity and verification](releases/beta61.json)
- [Licensing and outstanding issues](../LICENSING.md)

The beta61 preview passed the native self-test and offline navigation and panel border checks in both orientations on a OnePlus 7T. Live site switching and compatibility with other hardware remain unverified. See the [historical beta24 guide](BETA24.md) for the earlier interface.
