# AGENTS.md: NiuTV

Guidance for coding agents (Codex, Claude Code and others). Read first:
`DESIGN.md` and `docs/DEVELOPMENT.md`, then the series notes in
`../nx-zoo/AGENTS.md` (Switch pitfalls shared by all apps: focus safety, idle
rendering, quitting, crash debugging).

- Test without a Switch: the mock fnOS server and CLI selftest (see DEVELOPMENT.md).
- Vendored borealis patches live in `patches/`; re-apply after updating borealis.
- Keep `CHANGELOG.md` (Unreleased section) and `docs/DEVELOPMENT.md` up to date
  with every user-visible change or hard-won lesson.
- Releases go through `../nx-zoo/tools/release.sh NiuTV`.
