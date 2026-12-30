# OBS Setup Plugin Architecture

This document outlines the architecture of the OBS Setup Plugin, designed to automate 70–80% of the setup process for 80–90% of users. The plugin is modular, testable, and extensible to accommodate different system configurations.

## Directory Structure

```
/src
  /detection      # System detection (CPU, platform, webcam)
  /audio          # Microphone setup check, reminder, troubleshooter
  /hotkeys        # Scene hotkey bindings + shortcut reference dock
  /profile        # New profile & scene collection creation
  /settings       # Plugin-owned settings (preset, audio)
  /sources        # Scene & source creation (+ bundled overlays)
  /filters        # Audio filter application (RNNoise default)
  /monitoring     # Local recording test & metrics
  /ui             # Setup dialog and user interaction
  plugin-main.cpp
  plugin-support.cpp
  plugin-support.h
  /data
    /locale
    /overlays     # Bundled default overlays (1920x1080, original/CC0)
  /cmake
  CMakeLists.txt
```


---

## Module Breakdown

### 1. /detection – System Detection

**Purpose:** Detect system capabilities and available devices (CPU, platform, webcam)

**What We Can Detect:**
- ✅ CPU core count (via `std::thread::hardware_concurrency()`)
- ✅ Which platform (Windows/macOS/Linux)
- ✅ First available webcam (via OBS device enumeration)

*Note (2026-09-28): Encoder detection removed from scope. Encoder selection is handled by OBS's Auto-Configuration Wizard, which probes encoders against real hardware. This module no longer recommends or selects encoders.*

**Detection Strategy:**

**Simple struct:**
```cpp
struct HardwareInfo {
    int cpuCores;              // Actual count from system
    std::string firstWebcam;   // First available webcam device id (empty if none)
    std::string platform;      // "windows" | "macos" | "linux"
};
```


**Error Handling:** Log errors, graceful degradation (missing webcam is not fatal — scene gets a placeholder text source)

**Unit Tests:** Simulate configurations with/without webcam, verify CPU count reporting


**API Surface:**

```cpp
class SystemDetector {
public:
    HardwareInfo detect();
    std::string getFirstWebcam();
};
```

---


---

### 3. /profile – New Profile & Scene Collection Creation

**Purpose:** Create a NEW OBS profile and scene collection (never modify existing), then hand video/encoder tuning to OBS's Auto-Configuration Wizard.

**Inputs:** User platform preference

**Outputs:**

* NEW profile: `Quickstart` (deduplicated to `Quickstart 2`, `Quickstart 3`, … if the name is taken — `obs_frontend_create_profile` requires unique names)
* NEW scene collection: `Quickstart`

**Critical:** Backup existing configuration before creating new profile

**Error Handling:** Rollback profile creation on failure

**Unit Tests:** Validate JSON creation, backup & rollback logic

**API Surface:**

```cpp
class ProfileManager {
public:
    bool createNewProfile(const std::string& name);
    bool backupExistingProfile();
    std::string deduplicatedProfileName(const std::string& base);
};
```

**Auto-Configuration Wizard trigger (NEW 2026-09-28):**

After switching to the new profile, the setup wizard offers a **"Run OBS's automatic tuner"** button instead of computing video/encoder settings itself:

1. **Primary path:** confirm the slot exists via `mainWindow->metaObject()->indexOfSlot("on_autoConfigure_triggered()")`, then invoke the wizard programmatically —
   `QMetaObject::invokeMethod(obs_frontend_get_main_window(), "on_autoConfigure_triggered", Qt::DirectConnection)` **from the GUI thread** (assert it; never from a worker thread — `DirectConnection` invokes the slot synchronously in the *calling* thread).
   There is no public frontend API for this; it mirrors exactly how OBS launches the wizard on first run. The slot is verified against the OBS 31.1.1 source tree (`frontend/widgets/OBSBasic.hpp`) — the SDK does not ship OBSBasic headers, so re-verify the slot name against source on each OBS major-version bump. `DirectConnection` is required: the slot runs the wizard's modal `exec()`, so the call blocks until the dialog closes, which is what makes before/after snapshot comparison possible (`QueuedConnection` returns immediately, before the wizard has even opened). Honor the `invokeMethod` boolean return: on false, use the fallback. When the plugin's own setup dialog exists, hide it before invoking OBS's wizard and show it again after — two stacked modals can leave OBS's wizard behind the plugin's on macOS and Wayland (review 2026-09-29).
2. **Fallback:** if the slot isn't found (future OBS versions), show a prompt guiding the user to **Tools > Auto-Configuration Wizard** manually.
3. **Skip option:** "Copy my current OBS video settings instead" — copies the previous profile's `service.json` (stream service, server, and stream key — `basic.ini` has none of these) and the Video/Output keys from `basic.ini` via the config API, for users who already ran the wizard and don't want to sit through the bandwidth test again. Forces `Output/Mode` to `Simple` — the plugin only manages Simple-mode settings in MVP, and a copied `Advanced` mode would make its preset writes no-ops; the skip-option UI text must say this. **Security:** `service.json` holds the stream key — the copy path must never log its contents (log the source/destination paths and byte counts only).
4. Completion detection: snapshot the profile's Video/Output config keys before invoking; when the modal dialog closes (the `DirectConnection` call returns), compare — if unchanged (the user cancelled), ask whether to continue applying plugin-owned settings to the unconfigured profile or re-run the wizard. Then the user clicks **Continue** and setup proceeds.

*Why not rebuild it:* the wizard runs real per-server bandwidth tests with scoring, top-down encoding probes, and CPU-tier caps — battle-tested over years. The plugin's value is everything around it (scenes, sources, audio, overlays, validation), not re-deriving bitrate tables.

**Possible solution for Video Capture Device with Placeholder**

```// Add Video Capture Device source (will show error/black)
obs_source_t* cameraSource = obs_source_create(
    "dshow_input",  // Windows
    "Camera Feed",
    nullptr,
    nullptr
);
obs_scene_add(scene, cameraSource);

// Add text overlay explaining how to configure
obs_source_t* textSource = obs_source_create(
    "text_gdiplus",
    "Camera Setup Instructions",
    textSettings,
    nullptr
);
// Text: "No camera detected\nRight-click 'Camera Feed' → Properties to select device"
```

---

### 4. /settings – Plugin-Owned Settings

**Purpose:** Apply the settings OBS's Auto-Configuration Wizard does *not* set.

**This module applies only what the wizard leaves untouched:**

**Applies:**
- NVENC preset → p5 default (stepped down the p1–p7 scale toward p1 by /monitoring if GPU-bound; verified against OBS 31.1.1 source, 2026-09-29). Exact profile keys per encoder (Simple mode): NVENC → `SimpleOutput` / `NVENCPreset2`; x264 → `SimpleOutput` / `Preset`; QSV → `SimpleOutput` / `QSVPreset`; AMD H.264/HEVC → `SimpleOutput` / `AMDPreset`; AMD AV1 → `SimpleOutput` / `AMDAV1Preset`. (`preset`/`preset2` are NVENC *encoder property* names, not profile config keys — don't write those.)
- Audio → 48 kHz, Stereo
- Recording → MKV format, auto-remux to MP4 where supported, Recording Quality → Indistinguishable

**Keyframe interval is intentionally NOT set by the plugin.** Verified against the OBS 31.1.1 source (2026-09-29): in Simple output mode — which the wizard forces — there is no keyframe-interval config path at all (`SimpleOutput` never reads one). The streaming service applies its recommended keyframe interval automatically via `obs_service_info::apply_encoder_settings` (invoked as `obs_service_apply_encoder_settings()` before encoders start), so Twitch's recommended 2 s applies. **Limitation:** services that publish no recommendation — notably the custom **"Other"** service — leave the encoder at its default interval; the plugin does not override it in MVP. A plugin-set keyframe would require Advanced output mode — deferred, not MVP.

**"Migrate to Advanced Mode" button** (scoped 2026-09-29; mappings verified against OBS 31.1.1 source):

* Enabled only when `Output` / `Mode` = `Simple`. Hidden or disabled otherwise.
* Streaming settings migrate 1:1 — the value strings are identical on both sides, so no translation table is needed:

| Simple source | Advanced target |
|---|---|
| `SimpleOutput` / `StreamEncoder` (UI string, e.g. `nvenc`/`x264`/`qsv` — NOT a libobs id; resolved via `libobsEncoderIdForSimpleEncoder()`, which mirrors OBS's `get_simple_output_encoder()` in `frontend/utility/SimpleOutput.cpp`) | `AdvOut` / `Encoder` — the resolved libobs id; validate via `obs_encoder_get_display_name()` before writing |
| `SimpleOutput` / `NVENCPreset2` (`p1`–`p7`) | `streamEncoder.json` → `preset` — identical value strings (verified in `plugins/obs-nvenc/nvenc-properties.c`) |
| `SimpleOutput` / `VBitrate` | `streamEncoder.json` → `bitrate` (int, kbps; verified in `nvenc-properties.c`) |
| `SimpleOutput` / `ABitrate` | advanced audio encoder's `bitrate` property (exact persistence location to verify at implementation) |
| `SimpleOutput` / `Preset` (x264, e.g. `veryfast`) | `streamEncoder.json` → `preset` (value strings to verify at implementation) |
| QSV / AMF / Apple presets | value-string mapping to verify at implementation — abort migration for unrecognized encoders rather than guessing |

> **OBS-upgrade note:** `libobsEncoderIdForSimpleEncoder()` mirrors OBS-internal logic (`get_simple_output_encoder()` in `frontend/utility/SimpleOutput.cpp`, constants in `frontend/widgets/OBSBasic.hpp`). The OBS frontend does not export this mapping, so the plugin cannot call it — the table is hand-maintained. **Re-diff it against OBS source on every OBS major-version upgrade.** The mapping fails safe (unknown UI strings → skip, never guess), so a stale table degrades to skipped encoders, not corrupt configs. Related hand-verified strings in the same area: `SimpleOutput/RecQuality="HQ"` (UI "Indistinguishable"), `SimpleOutput/RecFormat2`, `Video/AutoRemux`.

* `streamEncoder.json` is written as `obs_data` JSON into the profile directory — the same shape OBS's own settings dialog produces via `WriteJsonData`.
* `Output` / `Mode` is written as `Advanced` last, after all targets are staged.
* **Not migrated:** recording (`SimpleOutput` / `RecQuality` etc. have no Advanced equivalent — Advanced mode needs explicit rate-control settings). On completion the plugin shows a modal: "Recording settings cannot be migrated from Simple to Advanced mode — please set them yourself here," directing the user to Settings → Output (recording section).
* **Untouched (mode-independent):** `Video` section (base/output resolution, FPS), `Audio` section (sample rate, channels), `service.json` (service + stream key).
* **Failure rule:** if the Simple encoder id is missing or unrecognized, abort the whole migration with an error — never half-migrate. Implementation must also verify that a stream start picks up the migrated settings without an OBS restart.

**Error Handling:** Validate OBS constraints, fallback to safe presets

**Unit Tests:** Validate preset values, audio settings applied correctly

**API Surface:**

```cpp
class SettingsManager {
public:
    void applyEncoderPreset(const std::string& preset); // writes the exact Simple-mode profile key for the active encoder
                                                      // (NVENC: SimpleOutput/NVENCPreset2; x264: SimpleOutput/Preset;
                                                      //  QSV: SimpleOutput/QSVPreset; AMD: SimpleOutput/AMDPreset);
                                                      // default p5, stepping down toward p1 on GPU-bound
    void applyAudioSettings(); // 48 kHz, stereo
    void applyRecordingSettings(); // MKV + auto-remux + recording quality
    void migrateToAdvancedMode(); // 1:1 copies per the mapping table above; aborts on unknown encoder;
                                  // shows the recording-settings modal on success
};
```

---

### 5. /sources – Scene & Source Creation

**Purpose:** Generate scenes and add sources.

**Inputs:** Scene collection, available sources, user preferences

**Outputs:** Configured scenes with sources attached

**Bundled overlays (NEW 2026-09-28):** SceneBuilder automatically places the default overlays shipped under `data/overlays/` — Starting Soon / BRB / Stream Ending full-screen frames (1920x1080), a gameplay + webcam frame, and a subtle lower-third. The Stream Ending frame is for the actual wind-down (raid target, socials, schedule) — shown when the stream is genuinely ending, never as a mid-stream "ending soon" warning. All overlay assets must be original or CC0-licensed. At setup, SceneBuilder reads the actual canvas size via `obs_get_video_info()` — the wizard sets base resolution from the user's monitor (1440p, ultrawide, 16:10…), so 1920x1080 must never be assumed — and positions/scales overlays and the webcam PiP relative to it via bounds/scale. SceneBuilder copies the overlays into the plugin's config dir (`obs_module_config_path()`) and references the copies — scene collections store absolute paths, so referencing the install directory would break on plugin update/uninstall or when a collection is exported to another machine.

**Error Handling:** Log unsupported sources, skip invalid sources; if an overlay file is missing, log and continue without it (never fail setup over a cosmetic asset)

**Unit Tests:** Validate scene/source hierarchy and placement; verify overlay sources reference existing files

**API Surface:**

```cpp
class SourceManager {
public:
    bool addSourceToScene(const std::string& scene, const std::string& source);
    bool addBundledOverlays(const std::string& scene);
};
```

---

### 6. /filters – Audio Filter Application

**Purpose:** Apply the default mic filter chain (RNNoise is now the default noise suppressor — no runtime CPU → filter switching in MVP)

**Inputs:** Audio sources

**Outputs:** Applied filters

**Logic:**

* Default chain: RNNoise + Compressor + Limiter. Benchmark RNNoise's CPU cost on target hardware during implementation — it must be acceptable on min-spec machines before shipping as the default. Keep Speex + Noise Gate only as a documented fallback if RNNoise proves too expensive on min-spec hardware. (The old <60% CPU gate was measured on a near-idle desktop and is not a reliable signal.)
* Filters are applied **before** the /monitoring stability test, so the test measures the real configuration including RNNoise's cost. No test result feeds back into filter selection.

**Error Handling:** Skip individual filters if they fail, log errors

**Unit Tests:** Validate conditional filter logic

**API Surface:**

```cpp
class FilterManager {
public:
    void applyFilters(double cpuUsage);
};
```

---

### 7. /monitoring – Local Recording Test & Metrics

**Behavior (updated 2026-09-28; ordering updated 2026-11-08):** The 30-second recording test runs **automatically as the performance-validation step** of the setup flow with a progress dialog ("Making sure your PC can handle streaming…") — it is not offered as a skippable choice. Audio filters precede it (their CPU cost is part of the measurement); **scene creation follows it** (ordering decided 2026-11-08: the ladder's last rung can shrink the canvas, and running the test before any scene layout exists means a canvas change has nothing to distort — the accepted trade-off is that the test renders a near-empty scene, slightly understating rendering lag, while the encoder load it verdicts on is unaffected). It is also exposed as **Tools > Quickstart: Run stability check** for re-runs after hardware changes.

**Simultaneous measurement (updated 2026-11-08):** the check measures both encoders a streaming setup uses **at the same time**, because that is the load a stream-and-record session actually imposes. An earlier design switched recording quality to "same as stream" in memory so the recording output would run the streaming encoder; that is **impossible** — verified in the OBS 31.1.1 source, `SimpleOutput` reads `RecQuality` exactly once, in its constructor (`LoadRecordingPreset()`), so which encoder records is fixed when the output handler is built and no settings change, saved or in-memory, can alter it afterwards. The streaming side is therefore measured by a **StreamingProbe**: the plugin's own encoder + `ffmpeg_muxer` file output, built with the profile's streaming settings — the small settings construction OBS's `SimpleOutput::Update()` applies (rate_control CBR, bitrate from `VBitrate`, the family preset key; `preset2` for the FFmpeg NVENC id). Two hard-won details: the probe must also carry an AAC encoder (bitrate from `ABitrate`) or libobs refuses to start the output at all — silently (`can_begin_data_capture` → `audio_valid`); and service encoder overrides are not applied, because the frontend's service object is not reachable from the plugin API (an override would change bitrates, not whether the encoder can sustain the encode). In **combined mode** (the default) the probe and OBS's real recording output record simultaneously for 30 seconds, and the verdict is a verdict on the pair. One measurement fact shapes this: **OBS counts frames skipped by encoding once for the whole video pipeline, not per encoder** (libobs video-io: `video_output_get_skipped_frames` reads the counter on the root video output — verified in the 30.0.2 and 31.1.1 sources), so there is no per-side skipped split to report; rendering lag is likewise a pipeline figure. Attribution between the two sides is deliberately limited to what the measurement can support: stepping the streaming preset is the one adjustment the test can make live (the recording side has no steppable preset — OBS constructs its settings in code — and `RecQuality` is constructor-frozen), so a pass after a step proves only that **the combination works at the new preset**, and the results say exactly that. Before the test, the dialog offers one choice — a checkbox for people who never record — which selects **streaming-only mode** (the probe alone). A profile already recording at "same as stream" needs no probe: the frontend recording output *is* the streaming encode and is measured directly. Advanced output mode gets a single recording-output measurement: no probe, no stepping, report-only cleanup. **The verdict is the final attempt's tier** (`monitoring::decideOutcome`, a pure function): an earlier revision kept the first attempt's combined-window numbers as a separate "recording verdict" that could downgrade a later pass to a failure blamed on recording — three reviewers converged on it as a blocker, and the fields were deleted so the shape cannot return. A combined failure is attributed to the **Pair**, never to a side the shared counter cannot distinguish.

**Role:** validation, not discovery. The wizard's short probes pick the settings; this test catches what they miss — thermal throttling, background load, driver issues — under a sustained 30-second load. It runs **after** /filters so the measurement reflects the real configuration, including the default RNNoise filter's CPU cost.

**Retry policy:** on instability, the check retries with a maximum of 3 attempts in total (the first run plus up to 2 stepped retries), adjusting only the encoder's quality control — FPS/resolution/bitrate belong to the wizard and are never rewritten silently. Quality ladder per encoder, **as implemented**: **NVENC** preset stepped down the p7–p1 scale toward p1 (p1 = max performance); **x264** preset toward ultrafast. **QSV / AMF / VideoToolbox** currently get a single attempt and go straight to the warn/offer step: stepping vocabularies for them (QSV target_usage, AMF quality presets) are spec intent but **not yet implemented** — an unverified preset value is never written.

**The restart ladder (added 2026-11-08):** if the pair is still unstable after the live steps, the follow-ups are a ladder of explicit, individually confirmed choices — each the smallest change that could work, each verified by a retest — rather than one jump to the bottom. First, **lower recording quality one rung** (`HQ` → `Small` → `Stream`; the stored vocabulary and CRF mapping are verified against OBS 31.1.1's settings and SimpleOutput sources). `RecQuality` is constructor-read, so the step takes effect only at the next OBS launch: applying it restores the user's original streaming preset (the step is verified against the settings they'd rather keep), records a **pending retest** in the plugin's own state (`stability-ladder.ini`), and the next launch offers the verification run once (unless OBS is already busy — the prompt never interrupts a live session). Records are **per profile** — one section per profile plus an index of profiles holding records — so several profiles can have unfinished ladders at once and no ladder action ever overwrites another profile's record; a record whose profile no longer exists is dropped at startup. Silencing the reminder never deletes the record: an unfinished ladder is an unfinished setup, and the check's intro offers to pick up where it left off. A Stable/Marginal verification **that measured the recording side** clears the record; a streaming-only pass leaves it in place and says so, since it never measured what the step changed. The ladder's **last rung is the full rescue** (formerly "the conservative fallback"): recording quality "Same as stream" (one encode instead of two) **and** canvas + output at 720p30 @ 2500 kbps, x264 ultrafast — rendering at 1080p is the dominant strain on weak integrated GPUs, so the rescue lowers the canvas the way OBS's own wizard does, not just the output scale. Its confirmation warns about scene shapes whenever any scene actually holds items (a canvas change reshapes layouts on Quickstart and non-Quickstart profiles alike), and on a profile that is not plugin-managed it additionally recommends duplicating the profile first. The rescue is never offered on Advanced-mode results, whose settings it cannot write. Re-running the Auto-Configuration Wizard remains an alternative at every rung. Nothing on the ladder is ever applied without the user's explicit confirmation.

**Safety:** the test dialog has Cancel (a cancel ends the check as cancelled after cleanup and never starts another attempt, except that an already-pending error finish takes precedence over a later cancel (see monitoring-monitor.hpp)) and a 45-second timeout bounding each attempt's recording phase; the test refuses to start while streaming or recording is active. Cleanup deletes **only** files it can prove the test created (for the frontend recording: the exact path read from the recording output, whose name was absent from a directory listing taken before the attempt, in that same directory; the probe's file is test-created by construction — the plugin named and started it). Deletion waits for a bounded settle: the recording inactive, file sizes quiet for 2 consecutive seconds, and — when auto-remux is on — the remuxed MP4 having appeared (no OBS API reports remux completion; the file's appearance is the only observable trace). If that evidence does not arrive within ~20 seconds, the files are **left in place and reported by path**, never deleted anyway — deleting early can fail on Windows (file still open), and a broad delete could touch user recordings. Handle both outcomes: original MKV kept, or remuxed MP4 produced.

**CRITICAL: Asynchronous Execution Required**

The 30-second recording test MUST NOT block the main thread:

**Implementation Pattern:**
1. Start recording on main thread (OBS API requirement)
2. Start Qt timer on main thread to poll metrics every 1 second
3. Collect metrics in background (CPU/GPU stats don't need OBS API)
4. After 30 seconds, stop recording on main thread
5. Report results via Qt signals to UI

**Example:**
```cpp
class Monitor : public QObject {
    Q_OBJECT
public:
    void startRecordingTest() {
        // Main thread - start recording
        obs_frontend_recording_start();
        
        // Start timer for polling (non-blocking)
        m_pollTimer.start(1000); // Poll every 1 second
    }

signals:
    void metricsUpdated(const Metrics& m);
    void testComplete(bool success);

private slots:
    void pollMetrics() {
        // Check CPU/GPU stats (can be done off main thread)
        Metrics m = collectMetrics();
        emit metricsUpdated(m);
        
        if (++m_secondsElapsed >= 30) {
            m_pollTimer.stop();
            obs_frontend_recording_stop(); // Main thread
            emit testComplete(true);
        }
    }
};
```

**UI Integration:**
```cpp
// Wizard shows progress bar during test
connect(monitor, &Monitor::metricsUpdated, [](const Metrics& m) {
    progressBar->setValue(m.secondsElapsed);
    cpuLabel->setText(QString("CPU: %1%").arg(m.cpuUsage));
});
```

---

### 8. /ui – Setup Dialog & User Interaction

**Purpose:** Guided wizard for setup and confirmation

**Inputs:** Module outputs, user preferences

**Outputs:** Final configuration confirmation

**Wizard steps (updated 2026-09-28):**
1. Stream key guidance — the OBS wizard collects the streaming service and key in step 3; no separate platform question (the wizard already asks for the service). If the user cancels the wizard, the summary step offers to add the key manually.
2. Create "Quickstart" profile & scene collection, switch to it
3. **Run OBS's Auto-Configuration Wizard** on the new profile (programmatic trigger with manual fallback; "copy my current video settings" skip option) — see Module 3
4. Apply plugin-owned settings (NVENC preset, 48 kHz stereo)
5. **Microphone check** — one-click device assignment, live level meter — see Module 9
6. Scene/source creation with bundled overlays
7. **Stability test** — auto-runs with progress dialog — see Module 7
8. Audio filters — RNNoise + Compressor + Limiter (default chain), applied **before** the stability test so the test measures their cost
9. Summary & next steps (configure game capture, add stream key if missing)

**Tools menu items (registered via `obs_frontend_add_tools_menu_item`):**
- `Quickstart: Run setup wizard` — re-runs the full wizard
- `Quickstart: Run stability check` — standalone 30-second test (see Module 7)
- `Quickstart: Mic troubleshooter` — automated mic diagnostics (see Module 9)

**Error Handling:** Validate input, fallback if UI fails

**Unit Tests:** Test wizard flow, error dialogs

**API Surface:**

```cpp
class SetupWizard : public QDialog {
    Q_OBJECT
public:
    void startWizard();
signals:
    void setupCompleted(bool success);
};
```

---

### 9. /audio – Microphone Setup Check, Reminder & Troubleshooter

**Purpose:** Attack the #1 new-streamer support issue ("stream can't hear my mic") from both ends — prevention during setup, cure afterwards. The Auto-Configuration Wizard never touches audio, so this is fully plugin-owned.

**Setup-time mic check:**
- Enumerate audio input devices.
- Mic exists but not selected in OBS → show the device name with one-click **"Use this microphone"**.
- No input devices at all → prompt to plug one in, with **"Check again"** re-scan (never send the user into an empty dropdown).
- Live level meter ("talk to test") for visual confirmation of signal.

**Persistent reminder:**
- On every OBS launch, run a silent mic check — deferred (never a modal inside the finished-loading callback; use a queued invocation), and only for users who completed Quickstart setup (persisted flag). The silent check must not open the device in a way that triggers the OS microphone-permission prompt (notably macOS).
- If no mic configured → dialog with **"Set up now"** / **"I don't use a mic"** / **"Remind me later"**, persisted in plugin config (`$OBS_CONFIG/plugin_config/obs-quickstart-plugin/config.json`). Never nag after a deliberate choice.

**Mic Troubleshooter (Tools > Quickstart: Mic troubleshooter):**
- Automated checks first, one-click fixes where possible:
  - Configured Aux/mic device still present? (device enumeration vs. config)
  - Muted in OBS mixer, or volume slider at minimum?
  - Wrong device selected?
  - Track mismatch in Advanced output mode (mic on track 2, stream on track 1)?
- If all checks pass but the meter is dead → guided OS-level checklist:
  - macOS microphone permission for OBS
  - Physical mute button on headset
  - Windows exclusive-mode / device hijacked by another app
  - Push-to-talk / push-to-mute accidentally enabled, stray mute hotkey

**Error Handling:** Never block setup over audio — a missing mic degrades to the persistent reminder, not a setup failure.

**Unit Tests:** Device-present-but-unselected → offers one-click assign; no-devices → prompts re-scan; reminder-choice persistence round-trips.

**API Surface:**

```cpp
class AudioManager {
public:
    MicStatus checkMicrophone();          // configured / unselected / none-present
    bool assignMicrophone(const std::string& deviceId);
    void runTroubleshooter();             // automated checks + guided checklist
    void checkOnStartup();                // silent check + conditional reminder dialog
};
```

---

### 10. /hotkeys – Scene Hotkeys & Shortcut Reference Dock

**Purpose:** Make scene switching and common OBS actions discoverable for beginners who can't be expected to memorize shortcuts.

**Scene hotkeys:** plugin binds **Ctrl+Shift+1–6** to the created scenes (1 = Starting Soon, 2 = BRB, 3 = Just Chatting, 4 = Gameplay + Webcam, 5 = Gameplay Only, 6 = Stream Ended). Bound at scene-creation time via the OBS hotkey API, opt-in during setup, conflict-checked against existing bindings. Bare number keys are deliberately avoided — OBS hotkeys are system-global and would switch the live scene while the user types in chat or games. Rebindable in Settings > Hotkeys; the plugin honors the configured bindings at runtime, and the shortcut dock always displays live bindings.

**Shortcut reference dock:** a custom `QDockWidget` added via `obs_frontend_add_dock_by_id`, listed under **View > Docks > Quickstart Shortcuts**, showing:
- The scene → hotkey mapping (read from the bindings we created — always accurate)
- Common built-in OBS shortcuts beginners need: start/stop streaming, start/stop recording, mute mic, mute desktop audio, studio mode toggle (live bindings read where the API allows, otherwise labeled as defaults)

The dock lives in OBS's window chrome — it is physically incapable of appearing in program output, so it can never leak onto the stream. Enabled by default at setup; the user can hide it under View > Docks.

**Unit Tests:** Hotkeys bound to the correct scenes; dock lists exactly the bound mappings.

**API Surface:**

```cpp
class HotkeyManager {
public:
    void bindSceneHotkeys();   // 1–6 → created scenes
    void createShortcutDock();  // QDockWidget via obs_frontend_add_dock_by_id
};
```

---

## C++ Implementation Requirements

### Memory Management

* Use RAII for OBS objects
* Release via obs_*_release() or auto-release wrappers
* No raw pointers without clear ownership

### Thread Safety

* All OBS API calls on main thread
* Qt::QueuedConnection for cross-thread calls
* Worker threads only for performance tests

### Qt Integration

* UI uses Qt6 widgets
* QDialog with QWizard pattern
* Signals/slots for UI updates

### Error Handling

* Check all OBS API return values
* Log via blog()
* Graceful degradation allowed

---

## Execution Order & Dependencies

1. /detection — CPU, platform, webcam (no dependencies)
2. /profile — create "Quickstart" profile & scene collection, switch to it
3. OBS Auto-Configuration Wizard — triggered on the new profile (or copy-settings skip); owned by OBS, not a plugin module
4. /settings — encoder preset, audio (applies on top of wizard output)
5. /audio — microphone check & assignment
6. /sources — scenes, sources, bundled overlays (depends on profile & detection)
7. /hotkeys — bind scene hotkeys Ctrl+Shift+1–6 (opt-in), create shortcut dock (after sources)
8. /filters — default audio filter chain (after sources, **before** monitoring so the test measures the real config)
9. /monitoring — auto-run 30-second recording test (after profile, settings, sources, filters)
10. /ui — orchestrates all modules

**Critical:** /profile before the wizard trigger; wizard before /settings; /filters before /monitoring; /monitoring after initial setup

---

## Error Recovery

1. Do not leave partial config
2. Delete created profile if not finalized
3. Restore previous active profile
4. Log failure reason
5. Show user-friendly error message

**Triggers:** Encoder init fails, recording test fails 3+ times, user cancels, critical exceptions

---

## Plugin Configuration

**Storage:** $OBS_CONFIG/plugin_config/obs-quickstart-plugin/config.json
**Format:** JSON

**Stores:** Last used settings, user preferences, plugin version
**Never Stores:** Stream keys, OAuth tokens, PII

---

## Error Handling Pattern

1. Log error with context
2. Attempt graceful degradation
3. If critical, abort and rollback
4. Report user-actionable message

## Project Foundation

This plugin is built using the [OBS Plugin Template](https://github.com/obsproject/obs-plugintemplate) as a foundation, with the following customizations:

- Extended directory structure for modular architecture
- GitHub Actions CI (GitHub is the canonical repo since 2026-12-16)
- Custom module organization (detection, profile, settings, etc.)
- Qt wizard UI integration

The template provides:
- CMake build system
- Cross-platform compilation support
- Plugin entry point boilerplate
- Release packaging configuration