# Working on OmaView

Read `docs/omaview-spec.md` (the design this is built from) before changing
architecture, `docs/environment.md` before trusting any remembered Qt,
Quickshell or Omarchy API, and the relevant `docs/adr/` entry before changing
anything it covers.

## Source of truth

When sources disagree, this is the order:

1. The installed Qt / Quickshell / Omarchy on the target machine.
2. `docs/environment.md` and `docs/adr/` — facts already verified here, each
   with the command that verified them.
3. Official Qt documentation **for the shipped version** (6.11 here).
4. Quickshell documentation for the shipped version (0.3.1 here, not latest).
5. `docs/omaview-spec.md`.
6. Agent memory — last, always.

The spec has already been wrong once in a way that mattered: its §3.3
scaled-decode rule was measured on synthetic images and would have made 78 of
124 real images slower. Verify against the machine; record deviations as ADRs.

## Hard rules

- **Never edit anything under `/usr/share/omarchy` or `/usr/lib/qt6`.** Reading
  is encouraged.
- **Never let a Quickshell type into `src/`.** The C++ layer must stay loadable
  by a plain `QQmlApplicationEngine`, because that is the entire mitigation for
  the spec's highest risk: Quickshell's out-of-tree module loading is
  undocumented and could break. `scripts/check` enforces this structurally.
- **Never create a second long-lived Quickshell process.** The user's shell is
  `quickshell -n -p /usr/share/omarchy/shell`; killing it takes down their
  desktop. Test runs use `timeout` and are killed by PID, never by `pkill -f
  quickshell`.
- **A type with `QML_ELEMENT` lives in a header.** ADR-002; checked.
- **Never claim a performance number that was not measured on this machine.**
  Numbers go in `docs/bench.md` with the command that produced them.
- Personal images are benchmark input, never repository content. Publish
  aggregates, never files.

## Conventions

- Every non-obvious decision becomes an ADR in `docs/adr/`, stating the claim,
  the command that proves it, and its output.
- `scripts/check` before every commit; `scripts/check --portable` is what CI can
  run.
- Comments explain *why*, especially where the obvious implementation is wrong.
  Several places here look like premature optimisation and are not — the
  benchmark says so.

## Layout

| path | role |
|---|---|
| `src/` | C++ QML module. Decode, provider, directory model. No QML, no Quickshell. |
| `qml/` | The Quickshell-hosted UI. |
| `bench/` | `omaview-bench`, the corpus decode benchmark behind ADR-001. |
| `tests/` | Qt Test suite, run under `QT_QPA_PLATFORM=offscreen`. |
| `docs/adr/` | Decisions with their evidence. |
| `scripts/omaview` | Launcher. Phase 5 replaces it with a real client. |
