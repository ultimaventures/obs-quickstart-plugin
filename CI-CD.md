# CI/CD

GitHub is the canonical repository since 2026-12-16:
`github.com/ultimaventures/obs-quickstart-plugin`. GitLab is retired
(history exported; mirror/archive steps are the owner's).

- Pull requests run the build matrix (Ubuntu/Windows/macOS), format
  checks, CodeQL, and the repo-kit gate (`.github/workflows/gate.yml`).
- Merging to `main` does not auto-release. Releases are deliberate:
  the owner tags, and the tag run builds the publishable artifacts.
- Agents open draft PRs, watch Gate + CodeRabbit, and never merge or
  tag. The owner reviews and merges (squash, digest in the extended
  description).
