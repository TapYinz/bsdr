# BSDR for Android (initial port)

For the current interface, see the [Android guide](README.md).

Development port of BSDR's native terminal receiver to an Android app. The same
C++ renderer, profile/site setup, aliases and native P25 receiver run in process;
Java supplies an ANSI canvas, touch keys, USB permission and app storage. There
is no SDRTrunk, Termux or remote-decoder requirement at runtime.

The app opens with an isolated Demo configuration. The Input picker lists Demo
and connected USB devices, with Refresh to check the current inventory. Supported
RTL-SDR entries request Android USB permission; selecting a receiver opens BSDR
stopped. Use the Profiles shortcut at the bottom of panel 2 to configure a
profile/site, then Space or the main receiver button to start. Start/Stop stays
manual. Demo and USB settings are stored separately.

The dashboard supports portrait and landscape. Panel 1 contains the spectrum
and supplies space for Input, Settings and profile menus. Its dimensions remain
fixed while menus or editors open; lists scroll within the available space.
The on-screen keyboard appears at the bottom when no hardware keyboard is
available. Open the Input menu and hold its Rec row to start recording; tap Rec to stop.
Audio Test is in Settings. Panel 2 combines Now Playing, Aliases and Events,
with Filter/Sort/Hold on the right of its header and a Profiles shortcut below.
External keyboards retain the established BSDR keys; F1–F8 remain unassigned.

Initial target: Android 9+ (API 28), arm64-v8a. Device validation uses the OnePlus
7T/HD1901 running Android 16. Native output uses Android AAudio, and the vendored
USB backend wraps the file descriptor granted by UsbManager. USB mode defaults
to standard RTL2832/2838 devices; some other supported RTL IDs are included.
The initial port uses the single-carrier receiver. Linux's experimental multi-
process/multi-frequency mode is not enabled. Keep the app foreground for this
version; a background foreground-service lifecycle remains separate work.

## Build setup

The existing ARM64 Android cross kit is on `root@crhunter` in
`/root/Projects/SDR/touch-ui`. The build host is Linux ARM64 in that device's
chroot; deployment is Android/Bionic, not Linux/glibc. The Google x86_64 NDK
compiler is not executed on this ARM64 host. Native Clang 21 targets
`aarch64-linux-android28` against the retained NDK sysroot/libc++ headers.
Java/resources use the installed Android 34 platform jar, javac, D8, aapt,
zipalign and apksigner. This first artifact uses a dedicated development key.

`build-deps-7t.sh` prepares static OpenSSL 3.5.4, libsndfile 1.2.2 and mbelib-neo.
`build-native-7t.sh` compiles the decoder and JNI library, then `package.py` builds,
checks and signs the APK. Dependency source trees and fetched PFFFT/TETRA sources
are staged under `/root/Projects/bsdr-android/sources`; project sources under
`/root/Projects/bsdr-android/project`. The signing key stays outside source.
Artifacts are in `/root/Projects/bsdr-android/dist` and copied back to local
`android/dist` and Downloads after validation.

The retained libc++ 11 headers lack several C++20 conveniences. The deterministic
`prepare_sources.py` stages equivalent C++17 spellings for contains, prefix/suffix
checks and pi; canonical Linux source remains C++20. Android-specific hooks in
the canonical source exclude Linux-only multi-process code, reset terminal state
between sessions and resupply the granted USB descriptor before engine startup.
A clock-duration clamp uses its actual representation type on both platforms.

Portable ARMv8-A instructions are used; Clang's supported cortex-a76 tuning is a
scheduling approximation for the 7T's Kryo cores and does not enable extra ISA
extensions. GCC's combined cortex-a76.cortex-a55 tuning string is rejected by
Clang and is not used. Start conservatively at two build jobs; the small C
OpenSSL stage and the remaining decoder build were increased to four after checking available RAM and temperature.
No governor or persistent affinity changes are made. LTO/PGO are left off for the
initial development/debuggable APK: Linux profiles are not valid for Android,
and Android lifecycle/correctness validation comes first. No speedup or battery
improvement is claimed. APK packaging checks the ELF dependencies against public
Android libraries and includes third-party licenses. Native LOAD alignment is
requested at 16 KiB, separately from actual device-page validation.

## Verification hooks

The debug Activity accepts `test_capture=true` to save its current terminal text
in app-private `files/screen.txt`, and `core_selftest=true` to run BSDR's native
model/layout self-test before opening the terminal. `test_replay=true` uses the
bundled recorded-IQ fixture in a separate verification home with Volume forced
to zero. These are development checks, never default app input; no silent
switching from live radio to replay occurs. Ordinary startup is Demo and live
RF always needs USB selection and explicit Start.

Build and device verification results are recorded beside the resulting APK.
Live RF reception and physical audio intelligibility are distinct checks and
must not be inferred from startup, a spectrum, or a passing UI self-test.

## First device check — 2026-11-19

`BSDR-Android-arm64-beta1.apk` installs on the OnePlus 7T (API 36, 4 KiB pages).
Native core self-test returns 0. Touch Settings, page navigation, alias state
retention, Demo session restart, and manual native decoder Start/Stop pass. The
recorded P25 Phase 1 IQ fixture decodes TG 10384 and produces nonzero 8 kHz mono
WAV recordings with Volume 0. Final APK also resolves its fixture alias. Normal
Demo startup is restored after testing, without replay extras. Startup keeps the
software keyboard hidden until requested.

No RTL-SDR is attached to this test device: live USB/RF, physical audio and Phase 2
remain unverified. 16 KiB ELF alignment passes; a 16 KiB device has not been tested.
No sustained performance/battery claim is made. See `dist/build.json`,
`dist/verification.json` and `dist/iq-verification.json` for artifact evidence.

Android pthread functions are part of libc. Keep `CMAKE_HAVE_LIBC_PTHREAD=1` in
the native configure command: static try-compiles otherwise make FindThreads
select a nonexistent separate `pthreads` library.

## Touch layout update — beta 2

The Android dashboard divides its available terminal area equally between the
spectrum and lower panel. Its 110-column canvas uses an odd row count (at least
23) so both panels get exactly the same number of rows, with one help row below.
Text and touch-strip labels are slightly larger. Audio Test and Settings have
orange outlines without their F-key prefixes; external F9/F10 still work.
The insertion cursor blinks orange during setting edits. Swipe left in panel 2
for the next page and right for the previous page. Swipes are ignored during
edits, selectors, setup wizards, info and settings, preserving pending edits.
Linux layout and shortcuts are unchanged.

Beta 2 device checks pass: native core self-test 0, half-height geometry, orange
button hit targets, panel-2 swipe directions, edit isolation, invalid numeric text
rejection, Enter/Escape, and visible orange cursor blink across captured frames.
Evidence: `dist/layout-verification-beta2.json`, `dist/cursor-blink.json`,
`dist/layout2.png`. These UI checks use Demo and do not start RF or audio.

Beta 3 restores header Audio Test/Settings text to BSDR accent #6CD4CB and
matches outline/cursor color to existing gold/orange #F2C879. Native self-test 0;
header screenshot pixels verify original orange and teal with no #FFA640.
Other existing text/status colors retain their established palette.

## Combined listening view — beta 4

Recording is a top-border toggle immediately before Audio Test. Its dot is grey
when off and red when recording is enabled. Native recording errors leave the
setting unchanged. The old lower-border Recording field is removed. Radio
settings use even gaps based on their actual label/value widths, wrapping into
two balanced rows on narrower viewports.

Now Playing contains calls on the left and aliases on the right, with existing
audio/mute statuses and Play/Stop controls. Tap the alias side to focus its
Up/Down and Enter/Space controls. Swiping cycles Profile Setup, Now Playing and
Events; there is no separate Alias page. Existing four-ID panel orders are kept
compatible by ignoring ID 4, which is merged into Now Playing. Linux still uses
its existing separate-page layout.

Device checks: native core/model/layout tests pass, spacing and hit targets
checked at 80/110/180 columns, grey/red dot verified in screenshots, alias toggle
state retained after a full three-page swipe cycle. Native silent IQ replay
produces nonzero 8 kHz WAV after the top toggle; recording and decoder then stop.
Volume stays 0 for replay tests. Normal Demo is restored afterward. Evidence in
`dist/combined-verification-beta4.json`, `dist/record-dot-beta4.json`, and
`dist/recording-toggle-beta4.json`. Previous APK is in `dist/before-combined`.

## Hold to start recording — beta 5

The Recording button requires a hold before starting. The delay is at least
500 ms and honors a longer Android long-press accessibility setting. An orange
progress line shows the hold. Recording continues after release; tap to stop.
Short taps while off do nothing. Releasing early, dragging off, extra pointers,
CANCEL, focus loss, pause, resizing or detaching cancel a pending start.
The native recording command path and keyboard controls are unchanged.

On-device Demo checks pass for short tap, completed hold, continued recording
after release, tap-to-stop, CANCEL, drag-out and background interruption. Dot
screenshots confirm grey/red transitions; see `dist/hold-verification-beta5.json`.
Native core self-test returns 0. No RF or audible playback is used for these
input checks. Final APK: `BSDR-Android-arm64-beta5.apk`.

## Volume and receiver gestures — beta 6

Volume is now one top-border control beside Recording. It shows the percentage;
tap it to toggle global mute (`M` means muted) while retaining the percentage.
The duplicate Volume and Mute controls are removed from the lower border.
Swipe right/left inside the spectrum graph to increase/decrease volume. Each
48 dp of horizontal movement changes it by 5%, clamped to 0–100. Explicit mute
stays set until you tap Volume again.

Swipe up/down starting on a receiver setting to increase/decrease it. Frequency
uses 12.5 kHz steps without a profile; with a profile it selects configured
control candidates, retaining the existing stopped-receiver validation. Gain
and squelch use 1 dB steps. Each 32 dp steps once, with a bounded maximum per
swipe. Gestures are ignored while a setting editor is active. Lower-panel
horizontal swipes still change pages and do not change volume.

Sample rate has Auto and manual capture presets: 1.024, 1.536, 2.048, 2.4, 2.56,
2.88 and 3.2 Msps. Select while stopped, then Start. During reception the field
shows the detected capture rate. Recorded-IQ rate is fixed by its metadata.
Old saved automatic values migrate to Auto; new manual choices persist with a
`Sample rate mode` marker. A change doesn't silently restart or retune reception.

`patch_decoder.py` applies an Android-only capture override to the staged DSD
`optimal_settings` planner. It reuses DSD's existing fixed-device decimation,
resampling and hardware-rate readback path, retaining the protocol DSP target.
The receiver sets `BSDR_RTL_CAPTURE_RATE_HZ` before engine startup; Auto unsets it.
The patch is idempotent and leaves the canonical Linux decoder source unchanged.
`test_capture_plan.py --source DSD_SOURCE` extracts the actual patched planner
and its decimation helpers, stubs only USB/device calls, and checks Auto, 28
manual-rate/protocol plans, rate coercion, invalid input and restoration of Auto.
It passes on both build hosts. These are capture-planning tests, not live-RF
validation: the 7T has no RTL-SDR attached, so live decoding at manual rates still
requires a device check.

On-device tests pass for both directions of all four setting gestures, graph
volume, combined mute, editor isolation, and lower-page routing (18 checks).
Native core self-test passes. Evidence: `dist/gesture-verification-beta6.json`,
`dist/capture-plan-beta6.log` and `dist/gestures6.png`. Previous APK is under
`dist/before-gestures`. Existing development build profile is unchanged; no
LTO/PGO or sustained performance claim is added for this UI/rate-control change.

## Live controls, haptics and profile keyboard — beta 7

The bottom shortcut strip is removed. The panels fill the available terminal
height, keeping equal heights. Tap the top Input title for Demo/USB selection.
Profile Setup has an Edit border action; profile choices and site rows support
touch, and vertical swipes scroll lower lists. Existing keyboard shortcuts stay
available and F1–F8 remain unassigned.

Graph scrubbing now updates volume during MOVE events, in 1% steps per 8 dp,
clamped to 0–100. Haptics mark 5% boundaries. Receiver fields adjust live in their
existing step sizes rather than waiting for release. Gesture direction locks to
the selected action and release does not apply a duplicate step. Numeric editors
isolate gesture changes; sample-rate receiver restrictions remain unchanged.
Native integer-only gain formatting is respected during adjustments.

Native accepted recording start/stop and numeric changes send bounded private
OSC haptic acknowledgements. The Android view requests standard system feedback
only after acceptance: confirmation for record start, context click for stop,
and clock ticks for numerical steps. Feedback respects Android's haptic settings;
brief bounded queues handle multiple crossed notches without an extended tail.
Failed requests and unchanged values do not produce success feedback. The hold
to start / tap to stop recording behavior is retained.

An embedded keyboard replaces the spectrum interior only when a profile-editor
input field is active and no alphabetic hardware keyboard is detected. Site and
profile selectors, ordinary settings, and other text fields do not summon it.
The normal Android IME is disabled for the terminal. The embedded keys provide
letters, Shift, numbers/symbols, punctuation, Space, Backspace, Prev, Next/Save,
and Esc. Frequency entry rejects nonnumeric characters. Hardware keyboard
hotplug hides/restores the embedded keyboard without discarding the draft.
Cancelled or completed editing restores the graph. Unrelated input-device
notifications do not cancel an active drag.

The native renderer supplies profile-input metadata separately from visible
text. `test_capture=true` also exports app-private `ui-state.json` with actual
canvas geometry, keyboard eligibility and haptic request/acceptance counters for
on-device checks. Readback can lag by up to 500 ms; poll for state transitions.

Beta 7 device verification passes: native core test 0; volume and all four
receiver fields update while pointer DOWN; record start/stop and numeric haptic
requests are accepted, with completed effects in Android's vibrator service.
The profile keyboard types and navigates fields, hides/restores on alphabetic
keyboard hotplug without losing the draft, rejects invalid frequency symbols,
and stays hidden outside profile editing. A complete seven-field profile was
saved through the keyboard, read back and validated, then removed; original
profile hashes are unchanged. The test uinput keyboard emits no keys and is
removed automatically. `dist/verification-beta7.json` links the evidence.
The Demo-only device procedures are under `android/tests/`; check their guards
and the visible input before running. Exported state is asynchronous: poll it,
and let input-device reconfiguration settle after hotplug. Normal Demo is
restored after testing, without replay or capture extras.

Beta8 moves the Input control away from panel number 1 and draws its selection
menu inside the spectrum panel in BSDR colors. USB device selection uses the
same surface; Android still owns its required USB permission prompt. Touch or
Up/Down and Enter selects, Escape/Back cancels, and menu input never reaches the
receiver. Input selection is blocked while a setting editor is active.
Gain and Squelch retain live vertical swipes and their native inline editors.
Tapping either field opens a numeric OSK in the spectrum when no alphabetic
hardware keyboard is connected. Enter applies, Esc cancels, and native numeric
validation still applies to hardware and on-screen input. The OSK leaves both
possible receiver-control rows visible and preserves pending text on keyboard
hotplug. Other ordinary settings retain their previous keyboard behavior.

Verified on HD1901/API36 with the existing arm64 development build profile:
native core self-test 0, host self-test passed; in-panel menu keyboard navigation
and Cancel, both numeric editors with hardware/OSK, invalid letters, one-editor
isolation, apply/cancel, unplug draft preservation, profile keyboard regression.
`tests/device_receiver_edit.py` runs only against fresh visible captured Demo and
restores the original Gain/Squelch. Evidence: `dist/input-edit-beta8.json` and
actual `dist/input8.png`, `dist/numeric8.png` screenshots. No RF/audio test or
compiler-tuning changes were needed for this UI update.

Beta9 adds the same contextual numeric OSK to Frequency (native metadata mode9).
Decimals are enabled; negative values and letters remain disallowed. It follows
hardware keyboard detection, keeps the receiver controls visible, and preserves
the existing one-editor/Enter-apply/Esc-cancel behavior. No tuner or decoder
policy changed. `tests/device_frequency_edit.py` verifies decimal entry,
letter rejection, apply/cancel and hardware unplug draft preservation in Demo,
then restores the original frequency. Existing development arm64 profile reused.

Beta10 repairs launcher icon packaging without changing the original logo.
The source PNG has transparent edges; the old raw drawable could inherit an
unwanted launcher backing. `res/mipmap-anydpi-v26/ic_launcher.xml` now supplies
an opaque black adaptive background with a 22% foreground inset and the same
resource for regular/round icons. `package.py` recreates the resource directory
from source and copies the master into drawable-nodpi, preventing stale icon
resources. `IconCheck` is an explicit `test_icon` development export, verifying
Android loads an AdaptiveIconDrawable with black background and rendering the
actual device mask at 128/48/32px on light and dark surfaces. The installed 7T
preview (`dist/icon-check10.png`) was visually inspected: frame and glow fit,
black backing is solid, main lettering stays readable. No native code rebuild
or RF/audio tests were required; the beta9 native library is reused.

Beta11 checks each Profile Setup field before advancing. The frequency page
shows 24-1766 MHz and rejects invalid/empty/duplicate/trailing-comma candidates
there, with an explicit MHz-versus-Hz example. Save validation errors carry a
field index, so a bad frequency returns to step4 instead of appearing on the
optional identity page. Blank/whitespace URL and identity remain optional.
`beta/test_workflow_model.cpp` covers error routing and blank identity write/read;
`beta/test_profile_validation.py` drives the actual Android-layout terminal
through invalid MHz -> correction -> blank URL/identity -> saved profile in an
isolated temporary config. Native model and Android-layout self-tests pass.
The beta11 APK is built; installation is deferred while the user's unsaved
profile draft remains open, since replacing the base APK restarts the app.

Beta12 moves only the Profile Setup OSK to the bottom of the screen. With a
profile text field active and no hardware keyboard, the native profile panel is
drawn above the keyboard; touch coordinates on that panel are translated back
into native terminal rows. Its selected value, hint, validation error and Cancel
remain visible. Gain/Squelch/Frequency retain the spectrum numeric keyboard.
Keys and gaps in the keyboard area consume touches, preventing clicks through.
Hardware keyboards hide the OSK and restore the standard two-panel layout.

For isolated touch testing, `package.py --preview` builds package
`org.tapyinz.bsdr.preview`, with its own data directory and explicit original
Java activity class. Its temporary manifest must be named AndroidManifest.xml
for aapt. It can test UI while a main-app draft is open. Preview and main builds
share build paths: run package.py sequentially. Preview reports use
build-preview.json; normal builds keep build.json. Test procedures are
`tests/device_profile_bottom_preview.py` and `device_profile_save_preview.py`.
The normal beta12 update was installed only after the main process was closed;
all four existing profile .ini hashes were preserved. Touch tests currently
await the locked 7T being unlocked; no input is injected at the lock screen.

Beta13 adds sensor-driven portrait/landscape support. Portrait uses a 64-column
grid (25% larger text than the initial 80-column draft), keeping spectrum/panel2
vertically split. Now Playing and Aliases are full-width stacked sections within
panel2, with matching mouse/wheel hit regions. Landscape retains 110 columns and
the side-by-side listening sections. Portrait Volume/Recording use a second
header row; decoder Start is on that row too, avoiding Input overlap. Receiver
controls wrap into two rows, graph metadata stays clear, and key labels fit
inside their boxes. Profile hints are shorter and the wizard redraws its border
so underlying page text cannot leak onto it. Android resize preserves profile
editor metadata/layer, including bottom OSK and pending text through rotation.

`test_orientation` is accepted only by the isolated .preview package to test
both orientations without changing the phone's global rotation preferences.
`tests/device_portrait_preview.py` verifies stacked aliases, Play/Stop, moved
mute/recorder targets, rotation and pending editor preservation, bottom OSK,
MHz correction and a full save with blank optionals. Native core self-test0 and
`beta/test_portrait_model.cpp` cover section geometry, hit routing, receiver
controls, landscape restoration and intact wizard borders. Captured before/after
scaling and final screenshots are in dist; reports portrait-beta13.json. No RF
or audible-audio testing is needed for these layout changes; development arm64
build profile remains unchanged.

Final beta13 is installed on the 7T. All four original profile .ini hashes are
unchanged. Temporary preview app/data were removed and normal Demo restored,
without test extras or global rotation changes. Native regression for wizard
border and final device core self-test0 passed. `dist/install-beta13.json` records
the final artifact hash. Final screenshots: bsdr-portrait13.png,
bsdr-landscape13.png, bsdr-profile-portrait13.png (the profile capture includes a
transient Android startup toast; this is not part of the keyboard UI).

Beta14 draws the spectrum directly on Android Canvas. Native UI emits 512 display
amplitudes at 12-bit precision in bounded private OSC777 spectrum metadata; real
FFT bins use peak-preserving downsampling and the existing automatic vertical
range. Android no longer emits spectrum block glyphs. The Java view draws a
clipped, antialiased teal path, translucent vertical fill and subtle guide lines
in pixel coordinates, independently of terminal columns/rows. Frequency labels,
panels and touch gestures retain their geometry. Numeric/profile keyboards and
Input menus hide the plot; full-screen Settings explicitly clear it. Stale RF
publishes zero amplitudes. Linux terminal builds retain their character graph.

Checks: beta/test_canvas_spectrum.cpp covers continuous precision, peak retention,
empty terminal plot cells, stale data and Settings clearing. Android and regular
terminal core self-tests passed; device core result0. The isolated preview test
`tests/device_canvas_preview.py` checked 512-point receipt, empty terminal plot,
volume swipes/restoration, Settings clear/return, numeric OSK, Input menu and both
orientations. Actual screenshots were inspected before install:
`dist/bsdr-canvas-portrait14.png`, `dist/bsdr-canvas-landscape14.png`.
Final beta14 is installed on the 7T, all four original profile .ini hashes are
unchanged, preview/data removed and normal Demo restored. Artifact metadata:
`dist/build-beta14.json`, `dist/install-beta14.json`; phone Downloads also has
BSDR-Android-arm64-beta14.apk. No RF/audio/DSP or compiler-profile changes.

Beta15 makes the synthetic demo spectrum resemble an averaged narrowband RF
view. `beta/demo_spectrum.hpp` models irregular seeded noise with gentle temporal
correlation, mild band-edge roll-off and a weak DC leak. Channel power is added
in the linear domain, with flatter digital-channel tops and filter shoulders.
Physical channel widths remain fixed in MHz when the displayed span changes.
Demo status drives activity: continuous control, active/call/encrypted carriers,
packet bursts, weak fades and smooth attack/release into idle. This is a visual
PSD model, not generated IQ or calibrated RF; actual receiver FFT handling is
unchanged. The standard terminal demo uses the same model; no Linux binary was
installed as part of this Android update.

`beta/test_demo_spectrum.cpp` checks deterministic texture, channel width/span
invariance, control continuity, release and bursts. Existing Canvas peak/stale/
Settings tests and Android/terminal core self-tests passed. Device preview core0
and `tests/device_realistic_demo_preview.py` verified live 512-point updates and
captured different moments in portrait/landscape; screenshots in dist were
visually inspected. Final beta15 installed with four original profile .ini
hashes unchanged, preview/data removed and normal Demo restored. Artifact/report
metadata: dist/build-beta15.json, install-beta15.json, realistic-demo-beta15.json.

Beta16 raises the Android UI target to 60 FPS. Demo animation explicitly requests
its render tick even when call-table metadata is unchanged; previously adaptive
redraws could skip animated spectrum updates. Real input still uses actual FFT
publication cadence rather than fabricated samples. Display text uses 56 columns
in portrait and 96 in landscape, with a 21-row landscape minimum: about 14-15%
larger body text on the 7T. Volume retains mute/swipe behavior without an orange
outline. The recording button is now Rec with its grey/red dot; hold-to-start,
release-to-continue and tap-to-stop are unchanged. Portrait Rec and Audio Test
share the second header row. Internal Recording setting/config names stay intact.

Portrait Settings groups use one column, receiver numeric editors use compact
fields, and landscape Sort moves to the listening footer if the larger font
prevents it fitting the header. These keep controls visible at the narrower grid.
Device redraw counters (debug capture only) measured 59.5 FPS portrait and 60.3
FPS landscape over ~4 seconds each; spectrum updates were ~60 Hz. This is a Demo
spot check, not a claim about tuner FFT rate or sustained RF/audio performance.
`tests/device_ui16_preview.py` checked both headers, plain Volume mute, Rec short
tap/hold-start/tap-stop, Settings visibility and profile keyboard/draft rotation.
Host portrait-layout/core regressions and final device core self-test0 passed.
Screenshots reviewed: dist/bsdr-ui16-{portrait,landscape,settings}.png.
Final beta16 installed, four original profile .ini hashes preserved, temporary
preview removed and normal Demo restored. Reports: dist/ui-beta16.json,
build-beta16.json and install-beta16.json. Existing compiler profile unchanged.

Beta17 halves the normal spectrum panel from half-screen to about quarter-screen
(minimum five terminal rows), giving panel2 the remaining area. Volume is plain
text at the left of row1, aligned below panel number1. Rec and Audio Test both
fit on the top border in portrait and landscape; portrait RTL input uses a short
caption to leave room. The frequency axis adapts to the number of receiver
control rows, retaining a visible canvas plot in the shallow landscape panel.

Native layout now publishes the actual panel boundary through private OSC777
layout metadata. The Java view uses it for menus, editor reflow, receiver-field
hit testing, graph swipes and lower-page gestures rather than assuming a fixed
half-screen split. Numeric/profile editing and Input selection temporarily
expand the top area to the previous half-height for usable keyboards/menus.
Private CSI93 toggles the Input-menu expansion; it is not a user key assignment.
Closing/cancelling restores the compact layout. Real input status leaves room
for the moved Volume label. Decoder/FFT/audio behavior and font/FPS targets stay
unchanged; the installed Linux executable is untouched.

Host layout, Canvas and regular terminal core regressions passed; device core
self-test0. `tests/device_ui17_preview.py` checked both compact layouts, Volume
alignment/mute/swipe, top Rec hold/tap-stop, expanded Input/numeric editing and
return, page swipes at the new boundary, bottom profile OSK and Cancel mapping.
Screenshots inspected: dist/bsdr-ui17-portrait.png and bsdr-ui17-landscape.png.
Beta17 installed with all four original profile .ini hashes preserved. Temporary
preview/data removed and normal Demo restored. Build/install/test metadata is
under dist with beta17 names. Existing development compiler profile reused.

## Fixed menus and consolidated dashboard — beta 22

Settings, Input discovery, profile selection and site setup use panel 1 without
resizing either dashboard panel. Portrait keeps its small panel gap. Landscape
uses compact menus that scroll when necessary. Profile entry and setting edits
use the bottom keyboard, including touch controls for choice fields. A draft
survives rotation. The separate Profile Setup and Events tabs have been removed
from the Android page cycle; Linux keeps its existing pages.

Events scroll independently below Aliases; Pause and Limit are in Settings.
Aliases text is slightly larger while retaining the same column widths. The
Input/Rec group preserves hold-to-start and tap-to-stop recording. Refreshing
USB inventory leaves the active source running; selecting the already-active
Demo source also avoids restarting it. Unsupported USB devices are labeled and
cannot be opened as RTL-SDR receivers.

Native model/layout tests and `tests/device_ui22_preview.py` cover both
orientations, unchanged geometry through menus/editors, Settings scrolling,
numeric/text/choice keyboards, Filter/Sort, grouped recording, upper profile
setup and draft preservation on rotation, source refresh and event scrolling.
Device core self-test returns 0. Screenshots and `dist/ui-beta22.json` record
verification. These UI checks use Demo; they do not establish live USB reception
or audible playback. Only the latest standalone APK is retained on the phone.

## Hold in the header — beta 23

Hold now sits immediately to the right of Sort. Filter, Sort and Hold share the
right-aligned panel 2 header in both orientations, using compact `Name:value`
labels. The lower-border Hold control is removed. A long Filter value may be
shortened in the header; its editor retains the full query. Panel dimensions and
receiver Hold behavior stay unchanged.

## Recording inside Input — beta 24

Rec is an entry inside the Input menu, with a grey dot while off and red while
recording. It is no longer part of the Input header button. A short tap while
off does not start recording; hold to start, release to continue, then tap to
stop. Enter/Space follow the same hold/release behavior when Rec is selected
with a keyboard. Dismissing or refreshing the menu preserves recording. The
menu and both panels keep their existing dimensions.
