# Single-frequency listening in BSDR for Android

Open **Input** in panel 1. The square buttons list Playback, the mode switch and connected USB devices from left to right. Opening Input reads the current USB device list. Tap outside the buttons to close it.

Choose **Single** to replace the trunk dashboard with a tuner in panel 2. Select **Input → RTL-SDR** for reception. For simulated calls, use **Trunk → Sites → Profiles → Demo**. The **Show Demo profile** switch in Settings controls whether it appears. Choose the modulation and frequency, then tap **Enter Start**. Switching modulation restarts the receiver session in the stopped state.

| Mode | Use |
| --- | --- |
| NFM | Narrowband FM voice |
| AM | Amplitude-modulated voice, including airband |
| FM | Mono broadcast FM with 75 µs de-emphasis at a fixed 1.536 Msps capture rate |

The tuner accepts 24–1766 MHz. Actual coverage depends on the dongle and antenna. It does not support the medium-wave AM broadcast band.

## Tuning

- Tap **Set MHz** to type a frequency with up to six decimal places.
- Swipe vertically on a digit to tune by that place value. Tap the smaller number above or below it to step once. Left and right arrow keys select a digit. Up and down change it.
- Tap the step between **Set MHz** and **+ Save** to choose a channel spacing. Use **[-]** or **[+]** to step without changing digits.
- Tap **+ Save** to name a bookmark. Each entry keeps the frequency and modulation. Saving the same pair again changes its name. Tap a bookmark to recall it or **[x]** to remove it. Swipe the list for more entries.
- The spectrum still controls volume. Tap Volume to mute and use the gear for Gain and Squelch.

Tap **Trunk** to return to profiles. The two modes have separate receiver settings. Bookmarks stay on the device across app updates.
