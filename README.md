# Tableur

Tableur is a desktop spreadsheet application inspired by LibreOffice Calc. It is written in C++20 with Qt 6, is released under the MIT licence, and stores documents as OpenDocument Spreadsheet (`.ods`) files.

Status: **fresh start.** The first version was removed. The new plan is in [docs/ROADMAP.md](docs/ROADMAP.md). The old code is in the git history before the `chore/fresh-start` branch.

## Documents

- [docs/PRD.md](docs/PRD.md): product requirements
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): architecture and project rules
- [docs/ROADMAP.md](docs/ROADMAP.md): plan and milestones
- [docs/engine/API.md](docs/engine/API.md): public engine contract (the UI depends only on this)
- [docs/decisions/README.md](docs/decisions/README.md): architecture decision records

## Requirements

- macOS 13 or later (Apple Silicon or Intel)
- Xcode command-line tools
- CMake 3.25 or later, and Ninja
- Qt 6.5 or later (tested with 6.12.1), once the UI is added

Install the tools with Homebrew:

```bash
brew install cmake ninja qtbase
```

## Configure

```bash
export TABLEUR_QT_PREFIX="$(brew --prefix qtbase)"
cmake --preset macos-debug
```

Third-party code (GoogleTest, pugixml, libzip) is downloaded at configure time from pinned tags. There are no source targets yet, so building and testing do nothing until the engine is added.

## Versioning

Releases are tagged `vX.Y.Z`. Changes are listed in [CHANGELOG.md](CHANGELOG.md).

## Dependencies and licences

| Dependency | Licence | Use |
|---|---|---|
| Qt 6 | LGPL-3.0 (dynamically linked) | User interface |
| libzip | BSD-3-Clause | ODS packages |
| pugixml | MIT | XML |
| GoogleTest | BSD-3-Clause | Tests only |

## Licence

MIT. See [LICENSE](LICENSE).
