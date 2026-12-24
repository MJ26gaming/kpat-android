Foreword: This is a vibecoded port/fork. I used GPT 6.3 astra and Opus 5.6. I don't plan on maintaining this, but it seems like there's some good optimziations for spider's solver.

# KPat Mobile

KPat Mobile is a portrait-first solitaire application built in the KPatience
source tree. Spider, draw-one Klondike and FreeCell are available in the **Games**
picker. The Qt Widgets interface runs natively on Linux and on Android
arm64-v8a. Each game keeps its own saved deal and move history.

### Spider

- One to four suits, optional face-up starting cards, and KPat-compatible numbered deals.
- Tap a sequence to move it automatically, or drag it to choose a destination. Taps prefer the same suit, then another suit, then an empty column.
- Deal a row when all ten columns contain a card. Same-suit King-to-Ace runs are collected automatically. Tap moves and deals have short card animations.
- Undo, redo, restart, and hints. The bounded solver can provide a winning path when it finds one.
- Move count, active play time, a live solvability indicator, statistics by variant, and automatic local resume with undo and redo history.

In the overflow menu, **Find solution** searches the known deal, including
cards that remain hidden. **Play solution step** applies the next move.
**Hint** suggests a legal move or the next step of a known solution.
The status bar marks a position **Solvable** once a winning path is found.
**Solvability unknown** means the bounded search could not settle the result.
**Unsolvable** appears when no legal move remains.

### Klondike

Play numbered draw-one deals with stock recycling, automatic tap moves,
drag-and-drop, hints, undo, redo, restart, and automatic resume. Tap the
face-down stock to draw. Tap the empty stock slot to recycle the waste.

### FreeCell

Play numbered deals with four free cells, using the same numbering as
desktop KPat. Sequence moves are limited by the empty cells and columns.
Tap moves, drag-and-drop, hints, undo, redo, restart, and automatic resume
work as in Klondike.

The Linux mobile build and tests pass on Fedora Asahi Remix. The same
machine builds signed ARM64 debug APKs for the standalone Widgets probe
and Spider. Both pass APK signature and 16 KiB alignment checks. On a Galaxy S24, the Spider APK installed and passed portrait touch and
session-resume checks over wireless ADB.

See [BUILDING.md](BUILDING.md) for native builds, Android provisioning, and
deployment. [PORTING.md](PORTING.md) covers architecture, tested behavior,
and open issues. The upstream desktop application remains the default
configuration on Linux. License notices are in the individual source files
and [COPYING](COPYING).
