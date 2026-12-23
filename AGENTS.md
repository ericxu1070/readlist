# readlist

Qt 6 (QML) popup plus CLI that keeps an arXiv reading list as a Markdown note.
Full key table, CLI, and list format are in README.md.

## Layout

- `src/main.cpp`: entry point; no args opens the window, else runs the CLI.
- `src/cli.cpp`: CLI subcommands and the usage text.
- `src/Main.qml`: the whole UI, including key handling (`handleKey`).
- `src/paperlist.cpp`: parses and saves the list note (`ListFile`).
- `src/goal.cpp`: the finish-by goal and today's share of the queue (`Goal::plan`).
- `src/backend.cpp`, `src/library.cpp`, `src/metadata.cpp`: app state, saved PDFs, arXiv metadata cache.
- `src/theme.cpp`, `src/translator.cpp`, `src/i18n/`: Omarchy theme colors and translations.
- `src/skill/SKILL.md`: the agent skill that `readlist skill install` copies.
- `tests/readlist_tests.cpp`: unit tests (QtTest).
- `pkgbuild/`: Arch PKGBUILD, desktop file, icon.
- `readlist.pro`: qmake project for the app.

## Commands

- `bin/build`: qmake6 + make into `build/readlist`.
- `bin/test`: builds and runs the unit tests with `QT_QPA_PLATFORM=offscreen`.
- `bin/install`: builds, then `makepkg -fsi` in `pkgbuild/` (installs system-wide; do not run casually).

CI (`.github/workflows/test.yml`) installs the Qt 6 dev packages and runs `bin/test`.

## List file format

Markdown note with `## Queue` and `## Read` sections. Lines look like
`- [ ] [Title](https://arxiv.org/abs/ID) · added YYYY-MM-DD` (Read lines are
`- [x]` and add `· read YYYY-MM-DD`). Text above `## Queue`, other sections,
and unrecognised lines must round-trip unchanged.

## Config and env

- `~/.config/readlist/path`: line 1 is the list file, line 2 the PDF folder.
- `$READLIST_FILE`, `$READLIST_PAPERS`: override those two.
- Default list `~/.local/share/readlist/Reading List.md`; papers in `~/.local/share/readlist/papers`.
- Metadata cache `~/.cache/readlist/`.
- `~/.config/readlist/goal` (or `$READLIST_GOAL`): `deadline` and `start` dates for the Today tab (`src/goal.cpp`).
- `READLIST_NO_DOWNLOAD`: set to skip the app's automatic PDF downloads only (`src/backend.cpp`; tests set it). `readlist add --no-pdf` skips the CLI download.

## Do not

- Do not run the CLI or app against a real list: set `READLIST_FILE` and `READLIST_PAPERS` to temp paths first, and pass `--no-pdf` to `readlist add` to avoid downloads.
- Do not change the list format without a round-trip test in `tests/`.
- Keep README.md key table and CLI block in sync with `src/Main.qml` and the usage text in `src/cli.cpp`.
- Do not commit `build/` or `pkgbuild/pkg`, `pkgbuild/src`.
