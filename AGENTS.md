# Agent Instructions

## Working method
- Read this file, the README, contribution/build instructions, and relevant source before editing. Trace the actual call path and data flow; do not infer behavior from filenames or old notes alone.
- Check the current branch, worktree status, diff, remotes, and submodules before changing anything. Preserve existing user edits and uncommitted work; never reset, clean, force-push, or overwrite it to make a task easier.
- Make small, reviewable changes. Prefer short sequential shell commands whose failures remain visible; do not use `set -e`, `exec`, or `exit` to bundle multi-step work.
- Distinguish implemented behavior from plans, guesses, simulation output, and unverified hardware behavior.

## Plans, progress, and handoffs
- For substantial or multi-step work, keep the repository's plan, progress log, and engineering handoff current. Read them before work, update them as decisions or evidence change, and update relevant documents at the end of each work session.
- Record what changed, why, exact verification performed (commands and CI run links when available), results, remaining gaps, and next actionable steps. Do not mark work complete merely because code was written.
- Reuse the existing documentation structure. Create a new plan/progress/handoff document only when the work warrants a durable record; avoid duplicate or stale status documents.

## Verification and claims
- Before claiming success, inspect the diff and run the narrowest relevant tests, then broader build/integration checks affected by the change. Check formatting, generated outputs, and CI results where applicable.
- Add deterministic regression tests for bugs. Prefer fixtures and mocks; do not turn a test into a destructive or live-device operation.
- State exactly what passed, what failed, what was skipped, and what remains unverified. A host test, mock, emulator, or design-rule check is not proof of physical-device behavior.

## Automation and upstream work
- Put repeatable, deterministic checks in CI when practical, extending existing workflows rather than adding redundant jobs.
- When a change fixes an upstream defect or dependency issue, inspect the source project's current implementation and contribution rules. Keep local changes separable, preserve attribution and license notices, and send a focused upstream fix/backport when useful. Do not blindly merge upstream or overwrite project-specific work.

## Project-specific guidance
This repository is an initializing ESP32-S3 master plus distributed fan-controller firmware project for an MI50 cooling array. Its README defines an independent host simulator, protocol layer, firmware, tests, and a pinned `qemu_esp32` backend.

- Read the protocol specification, safety requirements, architecture decisions, and current plan/progress/handoff before changing state machines or wire formats. Update those records as requirements and verification change.
- Preserve the separation between the master coordinator, node-local PWM/tachometer operation, transport, and host tooling. Fan safety must not depend on USB, desktop software, or a functioning master.
- Test the protocol and control state machine in the deterministic virtual-node harness with fault injection: packet loss, malformed frames, stale commands, node reset, bus contention, tachometer stall, and communications loss. Add CI for the complete host suite and all supported firmware build targets.
- Use `qemu_esp32` to boot the actual ESP32-S3 firmware and verify modeled GPIO, PWM/LEDC, timer, watchdog, and transport behavior. Use physical boards and real fans for PWM electrical levels, tach feedback, current draw, thermal response, acoustic output, and fail-safe behavior not modeled by QEMU.
- Define and test a safe output state for boot, reset, watchdog, missing master, invalid command, and node communication timeout. Do not energize a fan array or test high-current outputs without a documented power-stage limit and controlled bench setup.
- Do not invent fan connector pinouts, PWM polarity/frequency, tach pulses-per-revolution, safe duty cycle, or thermal limits. Derive them from the exact fan and controller datasheets or measurements.

## Regular upstream and dependency review

This firmware project depends on ESP-IDF and the sibling qemu_esp32 emulator for target integration tests.
- At the start of work touching an integration, check the authoritative upstream repository, supported development branch, recent commits, tags/releases, changelog, and relevant security advisories.
- While the integration remains active, repeat this review at least monthly and before releases or major integration milestones. Record the review date, exact upstream refs/versions, relevant changes, and whether each was adopted, deferred, or rejected with a reason.
- Check for upstream fixes to known local issues, API/ABI changes, compatibility breaks, and security fixes. Do not assume a locally pinned version is current merely because it builds.
- Compare changes before adopting them. Prefer narrow, reproducible updates or backports over blind merges. Preserve local modifications, patch provenance, hashes, attribution, and license notices.
- Run the upstream component's applicable tests and this repository's integration tests after updates. Keep version pins when a newer revision is not yet validated, and explain why.
- Contribute generally useful fixes to the project that owns the defect when appropriate; link the upstream issue, PR, or commit in the local progress/handoff record.
