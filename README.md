## FingerSaber

FingerSaber 0.2.3 targets Beat Saber **1.47.0_38915** on Quest.
It uses Scotland2 0.2.0, beatsaber-hook 10.1.0 and BSML 0.7.1.

Build with QPM2, Android NDK 30, CMake 3.25 or newer and Ninja.

```powershell
qpm2 restore
qpm2 ndk resolve
qpm2 qmod zip
cmake --build build --target fingersaber-policy-check
```

In ModsBeforeFriday, select **Hand tracking** in the patch options. Apply
the patch and install `FingerSaber.qmod` with the 1.47 core mods.
Fully restart Beat Saber and enable FingerSaber in the mod settings.
With AutoPause on, the game pauses when it loses both hands.

**OpenXR is currently the only active backend.** Legacy Oculus hand tracking,
SDK hooks, polling and system-menu gestures are temporarily compiled out with
`FINGERSABER_OCULUS_HAND_TRACKING=0` in `include/HandTrackingBackends.hpp`.
Its code is retained behind compile-time guards for later restoration.
The backend selector is hidden; existing Auto or Oculus config values also use
OpenXR. If a hand loses tracking, FingerSaber releases its click and tells
Beat Saber that the corresponding controller has no valid pose. The game
can switch to the other pointer. The controller becomes available again
when the hand returns or OpenXR reports a physical controller.

OpenXR reads joints with `XR_EXT_hand_tracking` and pinch/readiness actions
with `XR_EXT_hand_interaction` (`/interaction_profiles/ext/hand_interaction_ext`,
`/input/pinch_ext/value`, `/input/pinch_ext/ready_ext`). It uses the game's
OpenXR instance, session, application space, and predicted display time.
The session comes from native lifecycle callbacks and is captured alongside the
joint sample. Unity's input-provider session query cannot clear that session;
it may report false while PICO's native OpenXR session is running.
No OVRHand, OVRSkeleton, or OVRPlugin tracking calls are used by this backend.
When available, `XR_EXT_hand_tracking_data_source` excludes controller-generated
hand poses. Some PICO runtimes advertise that extension but return valid active
joints with an empty source report. For that inconsistent output, the backend
uses the valid joints from the tracker that requested UNOBSTRUCTED data.
Explicit controller and inactive reports remain rejected on every frame.
Finger targets, opposite-hand clicks, menu smoothing, hand colors,
and miniature mode use the shared pose interface.

Fully restart Beat Saber after installing: extensions must be enabled when
the OpenXR instance is created, and gesture actions must be attached with the
game's action sets. An already initialized instance that lacks the extensions
cannot gain them during a scene change. Hand tracking remains idle if the
required OpenXR capabilities are unavailable; there is no Oculus fallback.
The source-report fallback is confirmed working on PICO: the supplied device
log shows 26 valid joints for both hands, pinch input, and miniature gameplay.
Before Oculus was disabled, Quest OpenXR and Oculus passed user hand-movement, pinch, gameplay, and
controller-switching checks on the session-fix build; the subsequent source-report
build also passed an OpenXR optical/controller filtering check on Quest.

The standard hand-interaction profile does not define a system-menu button.
OpenXR keeps native pause controls and auto-pause.

Run the native mock-runtime regression checks on the host (no headset or
Android toolchain needed):

```powershell
cmake -S tests -B build/host-tests
cmake --build build/host-tests --config Debug
ctest --test-dir build/host-tests -C Debug --output-on-failure
```

For the miniature world with sabers on fingertips, turn **Hands-Only Mode off**.
Turning it on selects full-size sabers controlled from the wrists.

Build an OpenXR diagnostic package separately from the normal build:

```powershell
cmake -S . -B build/openxr-diagnostics -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_ANDROID_NDK="$env:ANDROID_NDK_HOME" -DFINGERSABER_TRACKING_DIAGNOSTICS=ON
cmake --build build/openxr-diagnostics
pwsh ./scripts/createqmod.ps1 -qmodName FingerSaber-OpenXR-Diagnostics -buildDir ./build/openxr-diagnostics
```

Set `ANDROID_NDK_HOME` to the same NDK 30 used for the normal build.
Diagnostics default to OFF. The diagnostic build writes `[FSXR]` records with
runtime identity, extension setup, resolved hook addresses, lifecycle events,
tracker/action creation results, frame time, raw joint/source flags, pinch
values/readiness, saved backend preference and the reason OpenXR is unavailable.
Sample records are limited to one every two seconds per site, then every ten
seconds, with at most 120 records per site. Setup/lifecycle results are always
logged. Tracking and fallback behavior are unchanged.

After installing the diagnostic QMOD, fully restart the game and test visible
hands and pinching for 20–30 seconds.
Save the full logcat from startup or
`/sdcard/ModData/com.beatgames.beatsaber/logs2/Paperlog.log` before restarting
again. The startup marker is `[FSXR] diagnostics enabled`; filtering `FSXR`
finds the added records, but retain the full log for context.

The native build and package can be checked locally; menu interaction, saber
orientation, pause/resume and multiplayer require headset validation.

Recommend changing to 120Hz refresh rate for smoother gameplay.

__IMPORTANT__

Will Not work without Hand-tracking permissions! Patch the game with hand-tracking permissions enabled.  
This can be done e.g. using MBF: tools tab -> change permissions -> "Hand tracking" -> repatch game

__Description__

Miniature Beat Saber! A mod that uses Quest hand tracking on Beat Saber. Imagine yourself as a giant using your fingers as sabers! You can assign sabers to any finger, even on the same hand - customize this in the mod settings.
For a more classic experience, you can toggle the "Hands-Only Mode" to play with just your hands instead of fingers.
Should work with most mods, including Noodle Extension and Multiplayer.

__Note__

Disabled score submission (temporarily) when mod is enabled.

__Trailer/Gameplay__
- <https://www.youtube.com/watch?v=248STEHsC04>
- <https://www.youtube.com/watch?v=WoNJz0v4tvc&t=72s>
- <https://youtu.be/jcrPr5kpQXA?t=4>

Feel free to DM me on Discord @drumtool with problems, suggestions, etc.
## Credits
* Cover image by https://github.com/Austin-540
* Contribute [piskndar](https://github.com/piskndar)
* [zoller27osu](https://github.com/zoller27osu), [Sc2ad](https://github.com/Sc2ad) and [jakibaki](https://github.com/jakibaki) - [beatsaber-hook](https://github.com/sc2ad/beatsaber-hook)
* [raftario](https://github.com/raftario) 
* [Lauriethefish](https://github.com/Lauriethefish) and [danrouse](https://github.com/danrouse) for [this template](https://github.com/Lauriethefish/quest-mod-template)
