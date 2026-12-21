# BSDR for Android

[Download Android beta57](https://github.com/TapYinz/bsdr/releases/tag/android-beta57) and select **BSDR-Android-arm64-beta57.apk**. The release includes checksums, the project snapshot, and the decoder sources.

This private development prerelease runs on Android 9 or newer (API 28+) on 64-bit ARM devices. The app uses the existing development certificate with debugging disabled. Install over a compatible earlier build to preserve settings. Back up your profiles before uninstalling.

**Input → Playback** lists recordings in panel 2. Tap a recording to open the player. Back returns to the selected row. Tuning, bookmarks and exit confirmation also use panel 2. Android handles USB permissions and the export file picker.

## Start listening

1. Connect a supported RTL-SDR and antenna. Tap **Input** to refresh the device list, choose the receiver, and grant USB permission if asked.
2. Open **Profiles** in panel 2. Swipe to highlight a profile and tap to confirm it.
3. Under **Sites by name**, tap a site to return to Now Playing. The receiver uses a saved control channel or scans candidates. Tap another site to switch. Offline, a tap saves the site.
4. Tap **[Muted]** or **[Unmuted]** in Aliases to change listening preferences. Swipe vertically on the spectrum for volume. The gear opens Settings for gain, squelch, text size lock, and Demo visibility.

Use **Profiles → Demo** for simulated calls without a receiver. Use **Input → Single** for AM, FM, or NFM. Hold **Rec** to start a session and tap it to stop.

- [Single-frequency tuning and bookmarks](SINGLE.md)
- [Recording and synchronized playback](RECORDING.md)
- [Build instructions](BUILDING.md)
- [Package identity and verification](releases/beta57.json)
- [Licensing and outstanding issues](../LICENSING.md)

The beta57 preview passed the native self-test and portrait and landscape button checks on a OnePlus 7T. Live site switching and compatibility with other hardware remain unverified. See the [historical beta24 guide](BETA24.md) for the earlier interface.
