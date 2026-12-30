# OBS Quickstart

> **Status: in development — not ready for general use.** Test builds are
> published for feedback; expect rough edges and breaking changes.

New to OBS? Setting up for your first stream means dozens of settings
spread across menus you've never seen. OBS Quickstart does the setup for
you: it creates its own profile (your existing OBS setup is untouched),
applies sensible settings on top of OBS's own Auto-Configuration Wizard,
and runs a short stability check to prove your PC can actually stream and
record at those settings — fixing what it can, and asking before it
changes anything it shouldn't.

## What works today

- **Managed "Quickstart" profile** — created alongside your existing
  profiles, never modifying them; duplicates and renames handled.
  Delete it and you're back where you started.
- **Settings engine** — encoder preset and audio settings applied on top
  of the wizard's output.
- **Stability check** (Tools → OBS Quickstart: Run stability check) —
  measures streaming and recording together for about a minute (nothing
  is streamed live; test recordings are deleted afterwards), steps the
  streaming preset down live if your PC struggles, and offers a
  restart-and-retest ladder — down to a full-rescue fallback (one
  encode, 720p, 30 fps) — with a reminder prompt after restart so the
  fix gets verified.
- **Tools → OBS Quickstart** — the settings dialog.

## What's coming

Scenes + hotkeys · microphone setup & troubleshooter · audio filters ·
guided setup wizard. See [docs/roadmap.md](docs/roadmap.md).

## What it can't do for you

Some setup simply can't be automated by a plugin. You'll still want to:

* Connect your Twitch account via OAuth
* Connect your YouTube account via OAuth
* Retrieve or manually paste platform stream keys (Twitch/YouTube/TikTok)
* Configure third-party chat docks (Restream Chat)
* Certain third-party plugin configurations — we recommend:
    * Enable Replay Buffer
    * Enable Source Record Plugin (record individual sources separately)
    * Enable Move Transition plugin for smooth animations
* Full service-specific multi-output configuration (we recommend Restream
  over OBS Multiple RTMP plugin for beginners)
* OAuth-based alert account linking for Streamlabs / StreamElements

Edge cases (multiple GPUs, exotic Linux setups, 3+ webcams) are also out
of scope for now.

## Installing a test build

Requires OBS 31 or newer. Builds are unsigned, so your OS may warn you —
that's expected for a test build.

1. Download the build for your OS from
   [Releases](../../releases) (or the Artifacts section of a recent
   [Actions](../../actions) run for the newest test build).
2. Close OBS, and delete any previous copy of the plugin first.
3. Install:
   - **Windows:** extract the `-windows-x64.zip` into
     `%APPDATA%\obs-studio\plugins` (Win+R, paste that path), so you end
     up with `plugins\obs-quickstart-plugin\bin\64bit\obs-quickstart-plugin.dll`.
     If SmartScreen warns, choose "More info → Run anyway" for the
     installer/zip contents as prompted. Don't extract into
     `C:\Program Files\obs-studio` — OBS won't find it there.
   - **macOS:** run the `-macos-universal.pkg`. If Gatekeeper blocks it,
     open **System Settings → Privacy & Security** and click **Open
     Anyway**; repeat if the plugin itself is blocked at OBS launch.
     Don't copy files into `OBS.app/Contents`.
   - **Ubuntu:** `sudo apt install ./obs-quickstart-plugin-*-x86_64-linux-gnu.deb`
     (does not work with Flatpak OBS).
4. Open OBS and look under **Tools → OBS Quickstart**.

To uninstall: close OBS and delete the plugin folder from the same
location (Ubuntu: `sudo apt remove obs-quickstart-plugin`).

## Reporting problems

Open a [GitHub Issue](../../issues) with your OS, OBS version, what you
clicked, and what happened. The OBS log helps most: in OBS,
**Help → Log Files → Upload Current Log File**, and paste the link. The
plugin logs every decision it makes.

## Building from source

Built from the [OBS Plugin Template](https://github.com/obsproject/obs-plugintemplate);
CI builds Windows, macOS, and Ubuntu on every pull request.

```bash
cmake -B build
cmake --build build
```

The dialog tests (`stability_dialog_qtest`) need Qt Test. Ubuntu's
system Qt includes it; the obs-deps prebuilt Qt used on Windows/macOS
does not, so install a matching Qt 6.8.3 qtbase (which contains
QtTest) with [aqtinstall](https://github.com/miurahr/aqtinstall) and
point `QT_TEST_CMAKE_DIR` at its `lib/cmake` before configuring —
the same setup CI uses:

```bash
pip install aqtinstall
# macOS:
aqt install-qt mac desktop 6.8.3 clang_64 --archives qtbase --outputdir .qt-test
export QT_TEST_CMAKE_DIR="$PWD/.qt-test/6.8.3/macos/lib/cmake"
# Windows (PowerShell):
# aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 --archives qtbase --outputdir .qt-test
# $env:QT_TEST_CMAKE_DIR = "$PWD\.qt-test\6.8.3\msvc2022_64\lib\cmake"
cmake -B build
cmake --build build
ctest --test-dir build -R stability_dialog_qtest
```

See [docs/architecture.md](docs/architecture.md) for how it's put
together and [docs/user-flow-map.md](docs/user-flow-map.md) for the
end-to-end user journey.

## License

GPL-2.0 — see [LICENSE](LICENSE).
