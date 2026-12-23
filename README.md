# readlist

![readlist](docs/screenshot.png)

A popup for your paper reading list. Open it, pick a paper, press Enter, and
the PDF opens in the browser (a downloaded PDF opens in your PDF app). The list is a plain Markdown note (so it can
live in an Obsidian vault and sync), and a CLI lets agents add papers by
arXiv link with the real title fetched for them.

## Keys

| Key | Action |
|---|---|
| Enter | Open the paper (arXiv PDF) and close |
| Ctrl+Enter | Open the paper, stay open |
| Space | Show or hide the abstract (Up/Down keep browsing) |
| Up/Down, K/J | Select |
| Shift+Up/Down | Move the paper one place (in Queue) |
| Hold Shift+Up/Down | Move it to the top or bottom (in Queue) |
| R | Mark read (in Read, or a paper done today: back to the queue) |
| A | Add a paper; prefilled from the clipboard |
| S, / | Search titles and authors; Esc clears |
| D, Delete | Remove |
| Tab, Shift+Tab | Next or previous list (Today, Queue, Read) |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |
| Esc | Close the abstract if open, else the window |
| Q | Close the window |
| ? | Show the keys |

## A goal: Today

`readlist goal 2027-01-04` sets a date to finish the queue by. The window then
opens on a Today tab: the next papers in queue order, as many as the queue
spread evenly over the days left (papers read today count toward today, and
anything missed rolls into tomorrow's share). Above them are three bars: the
time left before midnight, today's papers done, and all papers done since the
goal was set. `readlist goal` prints today's share; `readlist goal off`
clears it. The goal lives in `~/.config/readlist/goal` (or `$READLIST_GOAL`).

## The list file

The first line of `~/.config/readlist/path` (or `$READLIST_FILE`) names the
note; without it the list lives in `~/.local/share/readlist/Reading List.md`.
The app owns the `## Queue` and `## Read` sections:

```markdown
## Queue

- [ ] [Paper title](https://arxiv.org/abs/2204.07137) · added 2026-11-08
- [ ] https://arxiv.org/abs/2311.07222     <- a bare link gets its title fetched

## Read

- [x] [Another paper](https://arxiv.org/abs/2503.06623) · added 2026-11-01 · read 2026-11-08
```

Everything above `## Queue`, any later section, and lines it does not
recognise are kept as written. Ticking a box under Queue in Obsidian files the
paper under Read. Titles, authors, and abstracts are cached in
`~/.cache/readlist/`.

## Offline PDFs

Adding a paper also saves its PDF (arXiv papers, local files, links ending in
.pdf) to the folder on the second line of `~/.config/readlist/path` (or
`$READLIST_PAPERS`, else `~/.local/share/readlist/papers`), and its line gains
`[[file.pdf|PDF]]`. Enter opens the saved copy in your PDF app. Put the folder
inside a synced Obsidian vault and the link opens on your phone too.
`readlist download` saves any not saved yet; for a local PDF with no arXiv
entry the abstract is read from the file with `pdftotext` (poppler).

## CLI

```sh
readlist add 2204.07137 https://arxiv.org/abs/2311.07222 [--bottom] [--json]
readlist add <link> --title "Title"     # skip the fetch (PDFs, login walls)
readlist add ~/Papers/paper.pdf         # a downloaded PDF; opens in the PDF app
readlist add <link> --pdf <file>        # keep a PDF you already have
readlist add <link> --no-pdf            # skip saving the PDF
readlist download [<paper>...]          # save PDFs not saved yet
readlist list [--read|--all] [--json]
readlist show <paper> [--json]
readlist read|unread|remove <paper>...
readlist move <paper> up|down|top|bottom|<position>
readlist open <paper>
readlist goal [<YYYY-MM-DD>|off]        # finish by a date; prints today's share
readlist path                           # print the list's file
readlist skill install [--dir ~/.claude/skills]
```

`<paper>` is an arXiv id, a link, or a queue position. Commands exit 0 or 1
with the reason on stderr.

## Build

```sh
bin/build      # build/readlist
bin/test       # unit tests, offscreen
bin/install    # makepkg -fsi: installs the app into the launcher
```
