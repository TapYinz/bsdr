# Recording and replay in BSDR for Android

Hold **Rec** in panel 1 until the dot turns red. Tap **Rec** to finish. Switching inputs or modes ends the session. The gear at the lower right of panel 1 opens Settings.

Each session pairs a mono 48 kHz, 16-bit WAV with a matching .bsdr timeline. The WAV captures audio sent to Android by BSDR, including quiet intervals. Demo has simulated calls and no voice audio. Muted or unavailable audio cannot be recovered from the timeline. Allow about 346 MB per hour for audio plus the timeline. A session stops at six hours, or sooner on a write or buffer error.

Stop reception and recording, then choose **Input → Playback**. Panel 2 lists recordings newest first. Tap a session or use the arrow keys and Enter to open it, then press **Play**. Back returns to the selected recording in the list. Scrub the time bar or tap an event to jump to its recorded position. Now Playing shows the call table at that point. Events lists history up to the playhead, newest first. Multiple events from the same update share a position.

**Export** uses Android's file picker to save a ZIP containing both files. Export before clearing app data or uninstalling. The player opens recordings in BSDR's local library.

## File format

The .bsdr file contains UTF-8 JSON, one object per line. The header gives the format version, sample rate and companion audio filename. Each following line includes the elapsed milliseconds from recording start, receiver frequency in MHz, profile name, a complete snapshot of calls and the new events since the previous update.

- Each call stores status, MHz, talkgroup, name, source ID, protocol, foreground RGB and background RGB.
- Each event stores the displayed local time, message and state number. Entries within an update are newest first.
- For a given playback position, use the last snapshot at or before that time and accumulate events through that snapshot.
