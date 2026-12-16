# User-flow map

Hand-rolled v1 (2026-12-16) from `src/ui/` — the end-to-end journey a
user actually takes, every branch included. Purpose: make gaps visible
(error with no message, branch with no next step, decision creep) and
give UX/new-user persona reviews a surface to review against. Update it
in the same PR as any user-facing flow change.

◆ = a decision the user must make. Guardrails (ruled 2026-12-16): happy
path ≤3 decisions total; failure paths ≤1 decision per rung with one
recommended action; ≤1 launch prompt per launch; confirmation only when
restart-required, destructive, or leaving the managed profile.

**Decision count today:** happy path **2** (start check; close results —
the streaming-only checkbox is a third, deferrable, see gaps). Worst
path (Unstable → ladder → restart → retest fails → rescue): **~8**.

## 1. Install & first run

```mermaid
flowchart TD
    A[Download test build<br/>Releases / Actions artifact] --> B{OS}
    B -->|Windows| C[Extract zip to<br/>%APPDATA%/obs-studio/plugins<br/>SmartScreen: More info → Run anyway]
    B -->|macOS| D[Run .pkg<br/>Gatekeeper blocked?}
    D -->|yes| E[System Settings → Privacy & Security<br/>→ Open Anyway]
    D -->|no| F[Open OBS]
    E --> F
    B -->|Ubuntu| G[sudo apt install .deb<br/>not Flatpak OBS]
    C --> F
    G --> F
    F --> H{Plugin in Tools menu?}
    H -->|no| I[⚠ No in-product help:<br/>README / log upload only]
    H -->|yes| J{Pending retest record<br/>for this profile?}
    J -->|yes, OBS busy| K[Prompt skipped silently<br/>record kept for next launch]
    J -->|yes| L[◆ Launch prompt:<br/>Run now / Remind later / Don't ask again]
    J -->|no / suppressed| M[Tools menu]
    L -->|Run now| N[Stability check intro]
    L -->|Later / Don't ask| M
    M --> O[◆ OBS Quickstart<br/>settings dialog]
    M --> P[◆ OBS Quickstart:<br/>Run stability check]
    O --> Q[Shows mode/encoder/preset<br/>◆ Apply Settings / ◆ Migrate to Advanced / Close]
    P --> N
```

## 2. Stability check

```mermaid
flowchart TD
    A[Intro: 'Let's make sure your PC<br/>can handle your setup'] --> B{Profile variant}
    B -->|Combined| C[Stream + record together<br/>◆ streaming-only checkbox]
    B -->|Shared encoder<br/>RecQuality=Stream| D[Single encode measured]
    B -->|Advanced mode| E[Recording only, report-only<br/>no preset adjustment]
    C --> F[◆ Start check / Cancel]
    D --> F
    E --> F
    F -->|Cancel| G[Dialog closes, nothing changed]
    F -->|Start| H{OBS busy?<br/>stream/record active}
    H -->|yes| I['OBS is busy right now'<br/>stop it, run again → Close]
    H -->|no| J[Running: phase label,<br/>FPS/CPU, countdown<br/>◆ Cancel]
    J -->|cancel| K[Cleanup, 'Stability check<br/>cancelled' → Close]
    J -->|error| L['The stability check<br/>couldn't run' + reason → Close]
    J -->|attempt done| M{Verdict}
    M -->|Stable| N['Your setup passed'<br/>preset stepped? ◆ Go back anyway]
    M -->|Marginal| O['Your setup is borderline'<br/>preset restored / ◆ restore if failed]
    M -->|Unstable, steps left| J
    M -->|Unstable, exhausted| P[Failure screen — see ladder]
    N --> Q[Close]
    O --> Q
```

## 3. Ladder (failure path)

```mermaid
flowchart TD
    A[Unstable results:<br/>'Your PC couldn't keep up'] --> B{Advanced mode?}
    B -->|yes| C[Report only, no rescue offered<br/>manual guidance → Close]
    B -->|no| D[◆ Up to 4 parallel options:<br/>quality step / full rescue /<br/>re-run wizard / go back anyway]
    D -->|Lower recording<br/>quality one step| E[◆ Confirm: X → Y,<br/>restart needed, retest offered]
    E -->|No| D
    E -->|Yes| F{Save OK?}
    F -->|no| G['Step not saved' +<br/>manual Settings path]
    F -->|yes| H['Step saved' modal:<br/>restart OBS]
    D -->|Apply full rescue| I[◆ Confirm: 720p30, one encode<br/>+ scene-shape warning if scenes<br/>have content + duplicate-profile advice]
    I -->|No| D
    I -->|Yes| J{Save OK?}
    J -->|no| K['Fallback failed' + reason]
    J -->|yes| L['Rescue applied' modal:<br/>restart OBS]
    D -->|Re-run wizard| M{Wizard trigger}
    M -->|busy / wrong profile /<br/>slot missing / invoke fail| N[Warning + manual<br/>Tools-menu path]
    M -->|completed / cancelled| O[Back to results]
    H --> P[User restarts OBS]
    L --> P
    P --> Q[Launch prompt — diagram 1]
    Q -->|Run check| R[Retest: original preset<br/>restored first]
    R -->|Stable/Marginal,<br/>recording measured| S[Record cleared<br/>ladder complete]
    R -->|Stable, streaming-only| T[Record kept +<br/>'fix still unverified' note]
    R -->|Unstable| A
```

Restore-failed (preset can't be put back) can surface from Stable,
Marginal, or ladder paths: warning names the preset and where to fix it
manually in OBS settings.

## Gaps & observations (2026-12-16)

1. **Install failure has no in-product branch.** Plugin missing from
   Tools menu → README/log only. Acceptable for test builds; needs a
   troubleshooting section before general release.
2. **Failure screen presents 4 parallel decisions** (diagram 3, node D)
   — both personas flagged this; guardrail says one recommended action,
   rest demoted. Not yet fixed.
3. **Streaming-only checkbox is asked pre-flight of everyone**;
   deferrable to the failure path.
4. **Two ladder info-modals** ("Step saved", "Rescue applied") repeat
   the confirmation dialog; removable per UX review.
5. **Results bodies stack caveats** (attempts, methodology, game-load,
   cleanup) with no Details disclosure.
6. **Settings dialog "Migrate to Advanced Mode"** sits beside Apply
   with no explanation of consequences in the flow — check copy before
   Sprint 6 wizard composition.
7. Launch prompt is currently the only launch prompt; mic reminder
   (Sprint 4) and wizard resume (Sprint 6) must share the one slot.
