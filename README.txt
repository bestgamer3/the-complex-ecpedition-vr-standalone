THE COMPLEX: EXPEDITION VR - STANDALONE ALPHA 3j (source build)
CONSTANT ADJUSTABLE VIEW SCALE / POSE-TAGGED SUBMISSION

Based on Alpha 3i, retaining the Alpha 3f common-projection build and the earlier Portal
RTX Alpha 7b tracking reference. No UEVR, licensing changes, or changes to
the game executable on disk. The existing D3D11 10-bit capture path remains.

INSTALL
1. Close the game. Run UNINSTALL.cmd from the installed Alpha 3i package.
2. Extract Alpha 3j into a new folder. Run BUILD_AND_INSTALL.cmd and select
   the Win64 folder containing TheComplexExpedition-Win64-Shipping.exe.
3. Keep Steam signed in and SteamVR ready. Use the same depth launcher
   that worked comfortably in Alpha 3i (ZERO_DEPTH, HALF_DEPTH, or normal).
4. Load into a level without wearing the headset. Confirm that the monitor
   shows two complete side-by-side views, then focus the game and press F6.
5. Test very briefly while seated only if comfortable. If the images do not
   fuse, stop wearing the headset. Do not try to force eye fusion.
6. If the zero-depth mode is comfortable, press Page Up to increase the
   baseline one quarter at a time, or F10 to restore measured IPD directly.
7. For physical crouch, stand upright in a clear tracked space and press F5
   with the game focused. Keep your head steady for about half a second.
   Use F1 only after confirming the in-game character is standing if the
   virtual stance becomes out of sync. Do not physically lie down to crawl.

ALPHA 3j REAL ZOOM-OUT / CONSTANT MAGNIFICATION
- The user's 11-second video shows a narrow-looking single view while
  turning and tilting. The clip alone does not establish exact headset FOV,
  whether SteamVR mirror cropping is involved, or the underlying cause.
- Alpha 3i fixed the optical ray mapping at scale 1.0. Increasing both
  source camera coverage and inverse UV coverage together preserves the
  same apparent scale; it cannot deliberately shrink projected objects.
  Alpha 3j separates those controls. Both UE cameras render a fixed wider
  source frustum, while the receiver independently samples a wider scene
  ray span. Default view tangent scale is 1.20 (projected near-center
  linear size is 1/1.20, roughly 83% of matched optical size). Scale 1.30
  is roughly 77%. Scale is constant through head movement. This is not a
  change in physical headset FOV or a verified correction of game zoom.
- F2 increases view scale by 0.05; F3 decreases by 0.05. Home restores
  the optical-matched mapping (scale 1). These keys do not change IPD,
  depth or the head tracking sensitivity in stereo. The standard source
  reserve is 1.35; no projection changes are made mid-frame. Both eyes
  sample the same tangent scaling about their common forward ray, with
  separate lens centers preserved. Controls use fresh stereo frames;
  tagged submissions mark the next frame discontinuous after a change.
- START_VR_WIDE.cmd starts at 1.30. START_VR_NEUTRAL_FOV.cmd restores the
  exact Alpha 3i source coverage and sampling (no widening in that session).
  For other depth/input launchers the default is 1.20; F9/F10/Page Up/Page
  Down remain depth controls. Optional advanced variables:
  COMPLEXVR_VIEW_SCALE=1.0..1.35 and COMPLEXVR_VIEW_LIMIT=1.0..1.35, set
  before the PowerShell line in a copy of a launcher.
- IMPORTANT: artificial magnification changes make the physical headset
  rays differ from rendered scene rays. This changes apparent motion gain
  and stereo disparity; it may worsen VR discomfort or reprojection.
  Prefer the neutral launcher if uncomfortable; stop using the headset
  if symptoms continue. Do not force stereo fusion. Wider source coverage
  can also cost performance or effective pixel density. The output remains
  1080x1200 per eye in the standard mode, not guaranteed native source detail.
- Retains Alpha 3i pose tagging, clean-effects defaults, 10-bit capture,
  snap turning, physical crouch, controller inputs and all depth options.
  The render-pose association remains best-effort. The fixed source
  projection may be altered by subsequent game camera/postprocess code.
- If zoom remains, collect both logs and F12 source/left/right BMPs at
  scale 1.0 and 1.20 in the same stationary scene. Save them separately
  because the capture filenames repeat. The log records the requested
  view scale, source projection, sampled angular span and source size.
  This will distinguish a working magnification adjustment from a later
  rendering override or mirror-only crop. Windows and headset untested.
- Source tests passed. Full Windows compilation and headset validation are
  still required. Test seated only if comfortable and stop at any discomfort.

REFERENCES FOR THE NEW SUBMISSION PATH
https://github.com/ValveSoftware/openvr/blob/v2.12.14/headers/openvr.h
https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-console-variables-reference

ALPHA 3h CONTROLS (RETAINED)
- Right Touch B holds keyboard E while pressed and releases E when released.
  Legacy OpenVR reports CV1 B as the right application-menu button (ID 1).
  Some published game controls specify F rather than E for interaction.
  START_VR_INTERACT_F.cmd maps B to F instead, if needed. That launcher
  starts at full stereo depth; use your usual depth keys or set the flag
  COMPLEXVR_INTERACT_F=1 in your preferred launcher to retain its depth.
- Right thumbstick DOWN cycles manual stance: first deflection crouch,
  second crawl, third stand. Center the stick between gestures; no double-
  click timing requirement. Horizontal gestures still snap by 45 degrees.
- Keyboard adapter uses a 100 ms Left Ctrl pulse for crouch/stand and an
  850 ms Left Ctrl pulse to request crawl. The game's published controls
  describe short Ctrl for crouch and long Ctrl for crawl; the exact hold
  time and the exit-to-standing transition are assumptions, not verified
  against this game build. The mod does not read actual engine stance.
- Physical crouch uses the HMD standing-space Y height in meters. Calibrates
  after 400 ms of stable height on first active input or after F5. A drop of
  28 cm for 160 ms requests crouch; rising within 16 cm of the baseline for
  160 ms requests standing, if manual stance is standing. Invalid poses
  or interrupted tracking cannot trigger a new transition. Manual crouch
  and crawl take precedence over physical height. This changes the game's
  stance through the keyboard; it does not add independent 6DOF translation.
- Start in the game's standing stance. F1 resynchronizes the assumed stance
  to standing without sending a Ctrl command and recalibrates height. First
  stand normally in the game and in real life, then press F1. Use it if a
  manual keyboard Ctrl press, level transition or interrupted key pulse
  desynchronizes the controller. F11 pauses all controller/stance input.
- If seated play or bending down causes unwanted crouches, use
  COMPLEXVR_NO_PHYSICAL_CROUCH=1. To change the drop threshold, set
  COMPLEXVR_CROUCH_DROP=0.35 (meters, allowed 0.15 to 0.60). To adjust
  the crawl pulse, set COMPLEXVR_CRAWL_MS=1100 (350 to 2000 ms). To change
  legacy interaction button ID, set COMPLEXVR_INTERACT_BUTTON=1 (0..63).
  Set these before the PowerShell line in a copy of your preferred CMD.
- If all keyboard actions are ignored, use START_VR_INPUT_FALLBACK.cmd or
  set COMPLEXVR_CONTROLLER_SENDINPUT=1 in your usual launcher. Do not hold
  real Ctrl, E/F or WASD while the mod is sending the same keys.
- Published controls reference: https://steamcommunity.com/sharedfiles/filedetails/?id=3371323547
  CV1 Touch mapping reference: https://store.steampowered.com/news/posts/?appids=250820&enddate=1483491960&feed=steam_community_announcements

ALPHA 3g CONTROLLER INPUT (RETAINED)
- Left Touch thumbstick: up=W, down=S, left=A, right=D at neutral head
  heading. Diagonal input holds the corresponding two keys. Movement is
  digital WASD at the game's existing walking speed, not analog speed.
- Left stick follows the rendered heading by rotating the input into the
  original game movement basis and rounding to the nearest 45-degree
  direction. This assumes normal camera-relative WASD in the game.
  Arbitrary head angles are approximate; game controller/interaction rays
  have not been modified.
- Right thumbstick horizontal: native camera snap left/right by exactly
  45 degrees per deflection; return to center to turn again. Down changes
  stance without changing yaw. Both eye calls latch the same heading sample;
  the physical head tracking, common projection, FOV, IPD, depth controls
  and 10-bit capture remain from Alpha 3f.
- Controller input begins after F6 confirmation and first successful
  stereo submission. Center both sticks and release B to arm. It releases all mod-held keys on
  observed focus loss, SteamVR input capture, invalid tracking, F6/F8,
  rendering pause or session stop. F11 toggles controllers; disable them
  in menus if needed. F5 recenters physical head tracking and recalibrates crouch height without
  resetting the snap heading. Restart VR to clear the accumulated snap heading.
- Native stereo supports snap turns. Legacy MONO and MOUSE launchers
  support keyboard-based WASD, interaction and stances, not exact snap turns.
- Default controller input uses game-local keyboard messages (no global key presses).
  If the game ignores them, START_VR_INPUT_FALLBACK.cmd uses Windows
  SendInput scan codes while the game is focused. Avoid holding keyboard
  movement keys simultaneously with the thumbstick. The fallback can affect
  keyboard state globally; close the game or release the stick before
  switching windows. F11 disables input and releases tracked keys.
- Use the SAME depth launcher as the comfortable Alpha 3g setup. F9 is
  shared-view zero-depth, F10 full depth, Page Up/Down change stereo depth.
  The fallback launcher starts in full depth; press F9 if using zero depth.
- Optional advanced launcher environment flags (insert before the PowerShell
  line in a copy of a launcher): COMPLEXVR_INVERT_MOVE_X=1 or
  COMPLEXVR_INVERT_MOVE_Y=1, COMPLEXVR_BODY_MOVE=1 (ignore physical head yaw
  for movement, retain snap yaw), COMPLEXVR_LEFT_AXIS=0..4 or
  COMPLEXVR_RIGHT_AXIS=0..4 (override detected axis),
  COMPLEXVR_NO_CONTROLLERS=1 (disable controllers at startup).
- SteamVR must report valid legacy controller states for both roles. The
  runtime log records chosen axis, stick values, key mask and snap heading.
  If the controllers are not detected, wake both Touch controllers and
  check SteamVR controller bindings for this application. Do not change the
  optical settings to diagnose controller input.

WHAT THE ALPHA 3e SCREENSHOTS SHOW
The supplied 1920x1080 source contains two complete 960x1080 views. The
1080x1200 submitted images are almost exact resizes of those halves; no
major receiver crop or eye-half selection problem is visible. Corresponding
features show large horizontal offsets and also varying vertical offsets.
Some horizontal difference is normal because of physical IPD and asymmetric
HMD frusta. The images alone do not prove a wrong eye order, wrong IPD, or
which engine operation is causing the mismatch. No runtime log was supplied.

ALPHA 3f RENDERING CHANGES (RETAINED)
- Both UE source cameras now use the same centered, symmetric projection,
  with tangent coverage sufficient to contain both physical eye frusta.
  The receiver separately maps the optical rays of each OpenVR eye into its
  corresponding source view. No arbitrary image shift, zoom or eye swap.
  This separates game rendering from headset lens geometry and avoids
  depending on UE to render asymmetric projections correctly.
- F9 (zero-depth) deliberately uses the SAME centered source half for both
  outputs, reprojected to the two physical lens frusta. It removes stereo
  depth and tests a genuinely shared view, even if the game's two native
  views are not aligned. Output pictures need not be pixel-identical; the
  same ray is sampled in both. F10 returns to two separate cameras at
  runtime-measured IPD. Page Up/Down adjust stereo baseline by 25 percentage
  points. The optical centers and current view-scale setting are preserved. Changing depth
  invalidates old frames without resetting the current head heading.
- Existing Portal-style native head tracking and shared camera-center latch
  retained. Periodic pair logs report the actual world scale, eye separation,
  camera center, pose and rotation. They do not prove which pose the final
  captured Present represents.
- Standard output 1080x1200 per eye; game requested source 2160x1200 SBS.
  If the game clamps its window (as in the supplied 1920x1080 screenshot),
  the receiver resamples. True 1080x1200 source quality cannot be guaranteed.
- Historically Alpha 3f disabled stock motion blur, chromatic aberration and
  depth of field; Alpha 3i additionally requests disabling postprocess
  materials and lens flares by default (retained in this update). Original
  effects can be restored; actual runtime override behavior is untested.
- F12 after confirmation renders the outputs from the same receiver source
  frame before saving all three BMPs. Before confirmation it saves only
  the source. This makes screenshot comparison much more meaningful.

CONTROLS (game focused)
F4        Toggle native head tracking (pauses stereo while disabled).
F1        Sync mod to standing (first stand in game and real life).
F5        Recenter headset heading and recalibrate crouch height.
F6        Confirm SBS layout / start or pause stereo submission.
F8        Stop or restart OpenVR.
F9        Shared center / zero depth (no binocular stereo depth).
Page Up   Increase stereo baseline by 25 percentage points.
Page Down Decrease stereo baseline by 25 percentage points.
F10 / End Restore measured IPD, full stereo.
F11       Toggle controller input.
F12       Save source and submitted eye textures for the current mode.
F2/F3     Stereo: zoom out/in by 5 tangent-scale percentage points; mono: mouse gain.
Home      Restore headset-matched view scale (does not change depth).

LAUNCHERS
START_VR.cmd                 Normal stereo, full IPD, view scale 1.20.
START_VR_WIDE.cmd            Stronger zoom-out (1.30).
START_VR_NEUTRAL_FOV.cmd     Exact Alpha 3i optical mapping (1.0, no extra reserve).
START_VR_ZERO_DEPTH.cmd      Shared-view diagnostic, no stereo depth.
START_VR_HALF_DEPTH.cmd      Two-eye rendering at 50% baseline.
START_VR_CLEAN.cmd           Explicit clean effects (same as normal default).
START_VR_KEEP_MATERIALS.cmd  Keep custom materials; retain pose tagging.
START_VR_LEGACY_POSE.cmd     Old submission path; keep clean effects.
START_VR_ORIGINAL_EFFECTS.cmd Stereo with original game postprocessing.
START_VR_HIGH.cmd            Higher requested source/output resolution.
START_VR_MONO.cmd            Legacy single-view diagnostic, raw mouse tracking.
START_VR_MOUSE.cmd           Legacy mono with SendInput mouse tracking.
START_VR_MANUAL.cmd          F8 runtime start, F6 confirmation.
START_VR_NO_PROBE.cmd        DXGI probe disabled.
START_VR_INPUT_FALLBACK.cmd  Windows keyboard input fallback (full depth).
START_VR_INTERACT_F.cmd      B sends F instead of E (full depth).

IF THE EYES STILL DO NOT FUSE
Stop wearing the headset. With the game focused, capture F12 in shared-view
mode (F9) and in measured-IPD mode (F10), only while comfortable, or inspect
the monitor rather than wearing the HMD. Run COLLECT_LOGS.cmd after each
capture and copy the logs and BMPs into separate folders before the next
capture overwrites them. Send Alpha3j_launcher.log,
TheComplexExpeditionVR_Alpha3j.log, and the three BMPs. If zero-depth works
but full IPD does not, try half depth or the clean postprocess launcher.
The zero-depth shared image isolates final ray mapping from two-view geometry;
it is not a true stereo fix. If that still feels mismatched, runtime frusta,
optical mapping, game postprocessing or render/pose timing need further work.

LIMITATIONS
This is an experimental exact-build source patch. Portable projection and
head math tests are included; no live Windows compile, HLSL compile or
headset test is available in this environment. The UE hooks may be bypassed
or affected by later camera/postprocess operations. No guarantee of correct
stereo fusion, 90fps, native source resolution, direct physical leaning,
player-controller yaw updates or render-to-pose synchronization. No arbitrary
pixel shift is derived from the screenshots because it would be scene/depth
dependent and could make the next view worse.

Alpha 3j: all five portable tests passed (including independent view scale, frame pose and stance). Windows keyboard
message handling, legacy button state, actual game stance and the crawl key
sequence are not yet live-tested. Key delivery is not proof of stance changes. No analog speed, arm/hand models, tracked
interaction rays or true player-controller yaw changes are implemented.
