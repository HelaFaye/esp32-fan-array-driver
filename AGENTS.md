# AGENTS.md

These shared rules apply throughout this repository. More-specific nested AGENTS.md files add or specialize rules for their subtree. Follow the repository's CONTRIBUTING, security, build, and test documentation too.

## 1. Understand the actual repository state
- Read this file, README, relevant architecture/design docs, contribution/build/test instructions, and the source involved. Trace call paths, data flow, ownership, and external contracts before editing.
- Inspect active branch, tracking/upstream refs, recent commits, status, staged/unstaged diffs, untracked/generated files, remotes, and submodules. Do not assume the default branch is active.
- Preserve user/other contributors' work. Never reset, clean, force-checkout, force-push, or overwrite changes for convenience. Fetching is not permission to merge or rebase.
- Verify actual source revisions, dependency pins, target architecture, board/device/game revision, and runtime configuration. Treat old notes, names, summaries, and third-party claims as leads, not proof.

## 2. Make small, evidence-led changes
- Prefer the smallest fix for a demonstrated problem. Follow existing architecture, APIs, naming, formatting, resource, timing, and compatibility constraints; avoid speculative abstractions and unrelated cleanup.
- Do not invent measurements, pinouts, register meanings, protocol behavior, supported versions, or performance results. Label facts, measurements, derived values, estimates, hypotheses, and plans distinctly.
- Before changing APIs, wire/file formats, binary layouts, persistent data, or cross-repository contracts, identify consumers and compatibility/migration consequences.
- Add focused regression coverage for confirmed bugs. Keep unrelated refactors separate.

## 3. Plans, progress, and handoffs
- For substantial work, read the existing plan, progress/status log, decisions, and handoff first. Continue the existing record; do not create competing documents.
- Update plans when scope, priority, dependencies, or sequence change. Update progress as evidence arrives. At the end of each work session/turn that advances the project, update the relevant progress and handoff.
- Record date, changes/rationale, exact files/commits, commands and CI run links, observed results, unresolved questions, and what remains unverified.
- A handoff must work without chat history: branch/ref and commit, worktree caveats, authoritative docs, verified facts, failed/blocked checks, artifacts/logs, risks, and ordered next steps.
- Do not create tracking docs for trivial edits. Keep README, roadmap, issues, plan, progress, and handoff status consistent.

## 4. Verify the actual target
- Identify target architecture, OS, toolchain, SDK/framework, board/device revision, runtime, and configuration. Run narrow tests first, then broader affected build/integration checks.
- Inspect output and exit status. Run applicable format, lint, static analysis, sanitizer, unit/integration, packaging, generated-file, and diff/whitespace checks.
- Use the most accurate emulator for the actual target/peripherals; prioritize fidelity over raw speed, then optimize runtime. Prefer running the real target firmware/software image over host-only approximations when supported.
- For ESP32 firmware, use qemu_esp32 for ESP32-S3/C5 checks when its SoC/board/peripheral models cover the path. Preserve chip differences; one variant's model does not prove another.
- For GBA behavior, use mGBA or another validated GBA emulator. For other non-x86 targets, select an emulator that models that actual architecture/peripherals.
- A host build, x86 CI, mock, simulator, emulator, static analysis, or ERC/DRC pass proves only what that method covers. Use physical hardware for electrical, analog, RF, thermal, acoustic, mechanical, sensor, or timing claims not faithfully modeled.
- Report exactly what passed, failed, was skipped, and remains unverified. Compilation alone does not prove runtime, compatibility, safety, or performance.

## 5. Integrate CI into existing workflows
- Before adding a workflow, inspect .github/workflows, triggers, jobs, matrices, permissions, and reusable workflows.
- When an existing workflow has the right trigger and purpose, add the check as a step, job, matrix entry, or reusable-workflow call. Do not duplicate triggers or repeat setup/build/test work in a separate workflow.
- Add a separate workflow only for a genuinely distinct trigger, permission boundary, schedule, runtime/isolation need, or lifecycle that materially benefits from separation; document why.
- Add deterministic regression tests and CI for reproducible defects. Use fixtures/mocks for external services/hardware; routine CI must not depend on live endpoints or destructive device operations.
- For non-x86 targets, use an appropriate emulator, cross-toolchain, container, or correctly configured self-hosted runner. Keep hardware and long performance runs separate from fast regression gates.
- Verify the workflow on the actual PR/branch head and inspect logs/artifacts. A workflow file or queued job is not a passing test.

## 6. Review upstream and dependencies regularly
Applies to forks and to copied/vendored code, submodules, patches, generated code, and material dependencies.
- At least monthly while an integration is active, and before releases/major integration work, check authoritative upstream commits, supported branches, tags/releases, changelogs, compatibility notes, security advisories, and fixes for known local issues.
- When touching an upstream-derived component, check again; compare the exact local pin/vendor/submodule revision with the relevant upstream revision. Verify the real source repository and fork parent.
- Record date, upstream repository and exact refs/versions inspected, relevant changes, and whether adopted/deferred/rejected with reason. Use existing dependency/plan/progress/handoff docs; add a tracker only when useful.
- Do not blindly merge or update to latest. Preserve local adaptations and patch provenance; review diffs and API/ABI changes; adopt focused, reversible updates. Explain intentional pins and unvalidated newer versions.
- After updates, run relevant upstream tests and this repository's integration/regression checks. Recheck licensing, attribution, and security.
- Contribute generally useful fixes to the owning upstream project when appropriate. Record issues/PRs/commits and local backports; avoid unexplained private divergence.

## 7. Provenance, safety, terminal and Git discipline
- Retain provenance for technical claims: source/path/commit, datasheet revision/page, firmware/model hash, tool version, setup, reproducible command, units, and uncertainty.
- Separate raw observations from interpretation. Preserve negative results and contradictions; resolve or label them unresolved.
- Do not commit credentials, private keys, proprietary firmware/BIOS, copyrighted ROMs/assets, private device data, or excluded generated files. Prefer synthetic fixtures and documented local inputs.
- Default physical/destructive operations to read-only/simulation. Require explicit authorization for flashing, writes, calibration, high-current or irreversible actions; record target, operation, safe state, and recovery path.
- Prefer short sequential terminal commands with visible output. Avoid opaque multi-step shell chains; do not use `set -e`, `exec`, or `exit` to conceal/bundle failures. Verify command paths, capitalization, options, branch names, and tool versions. Never force-push shared history.
- Review the final diff, status, generated files, and test results before reporting.

## 8. Keep AGENTS.md current as the project evolves
- Treat this file as a living set of operational instructions, not a one-time policy snapshot. When work reveals a durable project-specific rule, corrected path or command, new build/test entry point, changed dependency/upstream relationship, emulator limitation, hardware constraint, recurring failure, security boundary, or useful workflow preference, assess whether AGENTS.md should be updated.
- Update the narrowest applicable AGENTS.md in the same workstream/session once the change is verified. Put subtree-specific rules in the relevant nested file; put repository-wide rules at the root. Do not duplicate a rule across files when inheritance already covers it.
- Keep instructions evidence-based and actionable. Prefer a concise rule and a pointer to the authoritative design/procedure document over copying large explanations or volatile status into AGENTS.md.
- Remove or revise obsolete, contradicted, overly broad, or disproven instructions when new evidence supersedes them. Check the rest of the file and relevant nested guidance for conflicts before editing.
- Do not add one-off task notes, guesses, personal commentary, or temporary debugging steps. Record transient findings in progress/handoff docs instead.
- Verify referenced files, commands, workflow names, branch names, and dependency versions against the current tree before recording them. At the end of substantial work, include any AGENTS.md maintenance in the diff review and handoff/progress note.

## Project-specific rules

This repository is developing an ESP32-S3 master and distributed fan-controller system for an MI50 cooling array. The default `main` branch is still a bootstrap scaffold; the substantial protocol, firmware, tests, and QEMU integration live on separately named work branches. Inspect the active branch tree before assuming any of those components or workflows exist.

- Read the protocol specification, safety requirements, architecture decisions, and current plan/progress/handoff before changing state machines or wire formats. Update those records as requirements and verification change.
- Preserve the separation between the master coordinator, node-local PWM/tachometer operation, transport, and host tooling. Fan safety must not depend on USB, desktop software, or a functioning master.
- Where the active branch contains host-native protocol or controller tests, cover malformed and corrupted frames, stale or replayed commands, lease expiry, node reset, tachometer stall, and communications loss. Keep these tests separate from ESP-IDF builds and QEMU firmware integration.
- Inspect `.github/workflows/` on the active branch before referring to a CI workflow. On the current `main` scaffold, `.github/workflows/ci.yml` is not present; when introducing CI, add one focused initial workflow, then extend it on subsequent work branches rather than creating duplicates.
- Use `qemu_esp32` to boot actual ESP32-S3 firmware only on branches where the firmware target exists and only for peripherals the pinned emulator models. QEMU boot is not proof of PWM waveforms or fan response. Use physical boards and real fans for electrical levels, tach feedback, current draw, thermal response, acoustic output, and fail-safe behavior not modeled by QEMU.
- Define and test a safe output state for boot, reset, watchdog, missing master, invalid command, and node communication timeout before enabling fan outputs. Do not energize a fan array or test high-current outputs without a documented power-stage limit and controlled bench setup.
- Do not invent fan connector pinouts, PWM polarity/frequency, tach pulses-per-revolution, safe duty cycle, or thermal limits. Derive them from the exact fan and controller datasheets or measurements.

## Upstream/dependency scope

The project depends on Espressif ESP-IDF and a pinned qemu_esp32 backend. Review SDK and emulator changes together and ensure emulated peripherals still match firmware driver expectations.


## Branch-specific work focus: closed-loop RPM controller and fan-acoustic synthesis

This branch contains the four-port fan controller, timestamped tach capture, per-fan PWM outputs, and an acoustic-synthesis handoff. The cooling controller is the safety authority; acoustic requests are a lower-priority setpoint source, never a safety override.

- Read `docs/FAN_CONTROLLER_FIRMWARE.md`, `docs/FAN_AUDIO_SYNTHESIS_HANDOFF.md`, `docs/PROGRESS.md`, and the relevant controller/tach/LEDC code before changes.
- Preserve the intended real-time partition and current implementation facts: the controller task is pinned to Core 1; a 1 kHz task period is a scheduling target, not a measured worst-case jitter guarantee. Do not claim simultaneous four-channel latch behavior where the adapter performs sequential LEDC API updates.
- Never use a Kconfig `bool` option as a C value: ESP-IDF leaves disabled bools out of `sdkconfig.h`. Test it with `#if` and map it to an explicit value. The `firmware-qemu` CI job compiles every optional fan feature via `ci/sdkconfig.all-features`; add new optional features there.
- The Core 1 control task is subscribed to the ESP-IDF Task Watchdog, which resets the chip on timeout (`CONFIG_ESP_TASK_WDT_PANIC=y`). Keep blocking work out of that loop: no console logging or driver calls such as PCNT reads. Publish to the telemetry snapshot in `main/app_main.c`, which Core 0 logs. Subscribe a task only after any init path that can delete it. `qemu/check.py` relies on the Core 0 `FAN_HUB_HEARTBEAT uptime_ms=` log line to run past the watchdog timeout; keep the two in sync. qemu_esp32 from patch 0045 fires ESP32-S3 watchdog stages, and `qemu/check_controller.py … hang` checks the Task Watchdog fires for a hung control task; earlier pins never fired it. Pin and fan behavior through the reset still need hardware.
- Keep commanded duty, applied duty, target RPM, measured RPM, tach edge timestamps, and simulation values as separate data. A missing tach signal is a fault, not proof of zero RPM or healthy operation.
- Maintain fail-safe behavior for boot, reset, watchdog, controller overrun, lost tach, over-temperature, communications loss, and stale remote commands. Cooling/stall/temperature/electrical protection must preempt acoustic mode immediately and deterministically.
- Treat MIDI as notes mapped to target blade-pass frequency/RPM, and WAV as a reduced pitch/rhythm/envelope score. It is sonification, not sample-accurate PCM playback. Do not add a speaker/DAC/codec as the primary output path.
- Do not lower four-wire PWM carrier frequency or PWM the fan's supply rail to create notes. Follow the Intel four-wire fan specification and the exact fan manufacturer's limits; use measured, per-fan RPM/acoustic calibration.
- Keep all physical acoustic, electrical, tach accuracy, thermal response, and failure behavior claims pending until recorded on the exact board/fan setup. Extend deterministic tests in existing CI; actual fan/logic-analyzer/microphone measurements are separate evidence.

## Branch-specific work focus: fan acoustic capture and analysis tools

This branch adds read-only acoustic/RPM/PWM capture analysis. The tool analyzes recordings; it does not control a fan or establish that a fan can safely reproduce audio.

- Read `docs/FAN_AUDIO_CAPTURE_TOOL.md`, `docs/FAN_PWM_AUDIO_RESEARCH.md`, and the relevant capture-tool tests before changing the analyzer.
- Keep microphone WAV time-zero synchronized with the RPM or PWM log. Reject non-monotonic timestamps and refuse to extrapolate outside the measured log range. Prefer tach-derived actual RPM over commanded setpoints and clearly label caller-supplied fixed RPM as such.
- Keep blade-pass frequency (blade count × measured RPM / 60), harmonics, PWM modulation peaks, commanded PWM carrier, and any inferred note/pitch as distinct measurements or interpretations. A microphone spectral peak is not by itself proof that the fan generated the expected mechanism.
- Preserve source capture immutability, hash and capture metadata, sample rate/channel/PCM details, microphone position/gain, tach calibration, fan model, ambient noise and test configuration. Never commit user recordings or copyrighted media; synthetic fixtures should be used in CI.
- The documented tool status is host-side analysis only with no repository-recorded physical fan capture. Do not present its output as measured fan acoustics until an actual capture and independent setup are recorded.
- Four-wire fan PWM is not an audio input. Preserve the research decision not to lower the carrier outside the exact manufacturer's specified range or PWM the 12 V supply. Do not add a speaker/DAC/amp as a substitute for the requested fan-generated sound path.
- Extend the existing CI workflow with deterministic WAV/CSV fixtures and analysis tests; no live microphone or fan is required in routine CI.
