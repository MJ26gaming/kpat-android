# KPat Mobile port

## Upstream checkout

The port started from commit `77d82731`. Local `master`, `origin/master`
and `upstream/master` pointed to that same commit. The existing remotes
are the `MJ26gaming/kpat-android` fork and `KDE/kpat`. Development is on
`mobile/asahi-spider`.

| Upstream component | Role and dependency |
| --- | --- |
| `CMakeLists.txt` and `src/CMakeLists.txt` | Build the KDE desktop application with ECM-generated headers, settings and logging; desktop resources; Qt Widgets/Svg/Xml; KF6 and KDEGames6; Freecell Solver; and optional Black Hole Solver for Golf. |
| `src/dealer.cpp` | `DealerScene` handles dealing, move checks, scene snapshots, history, hints, the solver thread, and saved games. Its APIs use graphics-scene cards and piles and call generated KConfig settings, localization and renderer helpers. |
| `src/dealerinfo.cpp` | Registers game factories, stable untranslated and legacy IDs, translated titles and desktop variants. Instantiation returns a `DealerScene`. |
| `src/libkcardgame/` | Implements card graphics items, pile layout, scene input, deck rendering and theme handling. Card rendering uses Qt Widgets and SVG. Theme configuration and downloads link KConfig, NewStuff, KI18n and other KDE libraries. |
| `src/spider.cpp` | Defines desktop Spider deck order and variants, scene-based move validation and automatic run collection. Its setup also creates KDE difficulty actions and uses generated settings. |
| `src/patsolve/` | Provides per-game search backends and adapters. Desktop Spider's search converts desktop piles into solver state and uses a singleton pool and shared stop flag. The common interface exposes Freecell Solver types and scene-card hints. |
| `autotests/` | Upstream tests cover the shuffle, Freecell and solve-by-name command paths, and optional Golf solving and solver layout formatting. |

The mobile gate in the root CMake file runs before KDE dependency
discovery. The Linux mobile build uses QtBase Widgets and Concurrent.
Android uses the same sources and adds Qt's Android platform plugin and
packaging. Qt Test is a Linux development dependency.

## Mobile contracts

- `src/mobile/spidergame.*` owns the tableau, stock, run collection and
  undo/redo. Its numbered deals reuse `src/shuffle.h`, with the same deck
  traversal and stock reversal as desktop Spider. The regression fixture
  checks both the initial tableau and first stock row.
- The model applies each intended move atomically, including new card
  exposure and any resulting runs. Stock rows are legal only when all ten
  columns are occupied. A deal wins once all eight runs have been collected.
- Linux and Android use the same `SpiderBoard` touch and mouse handlers.
  One pointer controls a gesture. The board computes its layout from
  available dimensions and Qt applies top-level safe-area margins.
- The game list in `src/mobile/main.cpp` associates a stable ID, translated
  name and widget factory. Each factory receives its own save path. Adding
  a game means registering another factory and implementing its rules and
  controls.
- The versioned session stores deal configuration, legal move journal,
  history cursor, elapsed time and statistics in one atomic Qt save file.
  Loading replays the journal through the same game rules, including the
  redo branch. Updates are saved after moves and changes, on leaving the
  game or deactivation, and periodically while the clock is running.
  `Played` starts at the first move. A win counts once per attempt even
  across undo and redo. Restart resets the clock and moves for the same
  attempt.
- An unreadable session is renamed with a `.bad` suffix and a new deal
  starts. Spider keeps its statistics when only the journal is invalid.
- Hints rank legal moves using visible information or follow a verified
  solution. Following them never repeats a position. Klondike suggests a
  draw only while a card in the stock or waste could be played. The status bar checks the current position after a short pause
  in play. Undo, redo and moves along a known solution keep that solution
  without searching. After an undo, Hint searches for a win that starts with
  a different move and shows the undone one if it finds none. Other changes cancel obsolete searches, and backgrounding
  suspends the check. A found winning path proves solvability. A position
  with no legal moves is unsolvable, and an inconclusive search reports
  unknown.

The mobile card faces and backs are drawn with Qt primitives and suit
glyphs. Upstream assets and licenses remain in place. Deal compatibility
follows the code of Josh Metzler, Stephan Kulow and Parker Coates in
[`src/spider.cpp`](src/spider.cpp), and
[`src/dealer.cpp`](src/dealer.cpp). See those files and
[`src/shuffle.h`](src/shuffle.h) for the original permission and copyright
notices.

## Toolchain findings

- **Observed locally.** Fedora Asahi Remix 45 runs aarch64 glibc 2.44
  with a 16 KiB page size. CMake, Ninja, GCC and native Qt 6.11.2 host
  generators work. The NDK archive, JDK, SDK packages, Qt archives and
  Commit451 replacements were downloaded and checked against their digests.
- **NDK r31 beta 1.** The stock Clang, LLD and LLVM utilities fail at
  startup on this host. Google's archive contains a musl jemalloc built
  for 4 KiB pages. Rebuilding upstream jemalloc 5.1.0 for 16 KiB pages
  restored native execution of the same LLVM tools and a successful
  Android C++ cross-link. The original library was kept. CMake and Qt
  generated the correct `linux-arm64` deployment host tag. [NDK startup issue](https://github.com/android/ndk/issues/2272), [NDK release notes](https://github.com/android/ndk/releases)
- **APK milestone.** The standalone Widgets probe and Spider compiled,
  packaged, and passed debug-signature, ABI, and 16 KiB alignment checks
  on the Mac. The first builds used Qt's 6.11.2 arm64-v8a target archive
  with the matching native Fedora host tools. A two-job QtBase 6.11.2
  cross-build then completed with NDK r31. Both APKs rebuilt and passed the
  same checks with that local Qt installation. AGP warned about the
  optional Google platform-tools and retained debug symbols in APKs.
- **Phone connection.** Once network access was enabled, `adb devices -l`
  found the authorized Galaxy S24 via wireless ADB. It reports
  1080 × 2340, density 480 dpi, and 4 KiB device pages. Wireless install
  and launch passed with the APK built against locally cross-compiled Qt.
- **Page sizes.** Asahi's host loader and Android's APK loader are separate
  checks. Run the native JDK, Clang, LLD and SDK replacements on the 16 KiB
  host. For Android, verify ELF and APK zip alignment and then run the APK
  on a device. [Asahi page-size notes](https://asahilinux.org/docs/sw/broken-software/), [Android 16 KiB APK checks](https://developer.android.com/guide/practices/page-sizes)
- **Fallback order.** FEX and `muvm` are installed. If a specific
  x86-64-only helper blocks the build, test that tool with Fedora's
  4 KiB `muvm`/FEX path while keeping compilation and Java native. Try
  a local emulated toolchain only if selective emulation fails.
  GitHub Actions requires approval. The APK builds completed natively. [Fedora FEX and muvm](https://fedoraproject.org/wiki/Changes/FEX)

## Verification and remaining work

- Linux CTest covers four difficulty levels, seeded deals, legal moves and
  stock, reveals, automatic collection, win detection, undo/redo, legal
  journal replay, hints and successful endgame solving. The interface
  test exercises touch taps and drag, full-column targeting, and session
  resume. The original shuffle tests run under the mobile configuration.
  An optimized native solver probe replayed winning paths from the initial
  position for four of the first eight one-suit deals, with about 95 MiB
  peak RSS for the probe process.
- On the Galaxy S24, the portrait layout clears the status and navigation
  bars. ADB touch tests verified tap-to-move and drag to open space in a
  valid destination column, undo, redo, a hint, and a stock deal. The
  app journal verified that redo survived a force-stop and that the deal
  and timer were preserved across backgrounding and resume.
- Cold launch took 798 ms on first install and 300 ms on relaunch.
  One memory sample after relaunch reported about 211 MiB PSS for the
  debug process. The rendering sample contained only four frames.
- Next device checks are landscape, gesture navigation, dense late-game
  layouts, and a 16 KiB Android runtime. Linux previews cover both
  orientations. Published SDK emulator metadata lacked a Linux ARM64
  binary and the AOSP CI artifact was unavailable.
- The desktop configure stops at missing ECM in this environment. Run
  the desktop build and existing CTest suite once its development
  dependencies are available.

## Additional games

Use the existing game registry and give each game its own saved session
under a stable ID. The Qt Core models can share `solitairecard.h` and the
deterministic shuffle. Keep action types and legality with each model.
Reuse card painting and session UI as the second game establishes what
is common. Preserve Spider's serialized moves and card encoding.

| Game | First playable rules | Regression fixtures |
| --- | --- | --- |
| Klondike | Seven tableau columns, alternating-color builds, King-only empty columns, stock and waste, and four ascending foundations. Start with draw one. | Compare the initial tableau and first stock draw against `src/klondike.cpp`. Test exposure after moving a card, stock recycling, foundation moves, undo, and win detection. |
| FreeCell | Eight tableau columns, four reserve cells, alternating-color builds, and four ascending foundations. | Match the numbered deal against `src/freecell.cpp`. Test the movable sequence limit with occupied reserves and empty columns, excluding an empty destination from the capacity. |
| Pyramid | Twenty-eight overlapping tableau cards. Remove exposed pairs totaling 13, or an exposed King alone. Include stock and waste. | Test the two covering cards for every interior position, pair and King removal, undo, and the pyramid-clear win condition. |
| TriPeaks | Three overlapping peaks. Move a free card one rank above or below the waste, or draw from the stock. | Test shared cover relationships, stock use, and the tableau-clear win condition. Set and test the Ace–King wrap rule for the chosen variant. |

Draw-one Klondike is playable from the Games picker. Its Qt Core model
uses the desktop deal order, verified by a numbered tableau and first-draw
fixture. Stock recycling, tableau rules, win detection, and undo/redo are
covered by Linux tests. Both boards use the same card painter and keep
their own save journals. On the S24, switching from Spider to Klondike,
tap-to-move, stock draw, undo, force-stop recovery and redo passed. The
Spider save was byte-identical after the test.

FreeCell is playable from the Games picker with desktop deal numbering.
Linux tests cover the numbered deal, the sequence limit, cells,
foundations, resume and win detection. Pyramid and TriPeaks have
no equivalent model in this checkout. Validate their layouts and rules
with self-contained fixtures. Add each picker entry when its game is
playable.


## Spider solver update, 23 December 2026

The singleton and missing desktop build dependencies described above reflect
the initial port. The current search is shared by desktop and mobile and
owns its data per solve. Desktop and mobile Release tests passed using a
local development prefix. See [SOLVER_BENCHMARKS.md](SOLVER_BENCHMARKS.md)
for performance, S24 measurements, the optional wider pass and remaining
validation. The phone measurements used an isolated benchmark executable.

## Mobile UI and phone update, 23 December 2026

KPat Mobile 1.1-debug (version code 2) keeps the keyboard focus ring
for tab navigation and uses transient press feedback for clicks and taps.
The three boards share a bounded native-resolution card cache and timed
movement. Spider also animates undo, redo and rejected drops. A new
interaction interrupts motion without changing the move journal.

* Linux Release build and all five mobile CTests passed, including button
  rendering, animation, interrupted undo/redo and solver checks.
* The existing Qt 6.11.2 source kit built an arm64-v8a debug APK with
  optimized C++ code. `tools/android/build-apk.sh app` now passes the same
  `-O3` flag by default. The deployment tree was
  `build-solver/ui-apk`.
* APK v2 signature, native ABI, ELF and 16 KiB ZIP alignment checks passed.
  Wireless ADB installed the update in place on the Galaxy S24. The final
  cold launch took 937 ms and the activity resumed.
* In the first build, Android Back backgrounded the activity with the Games
  dialog open and the Qt platform screen crashed. The manifest now routes
  Back through Qt's key handler. On the corrected build, Games opened and
  Back dismissed it without restarting the process. The button row looked
  identical before and after, with zero differing pixels. Both original
  game journals matched byte for byte. The saved Spider deal was already
  won, so the moving-card checks were performed on Linux.

## Card motion and hints, 24 December 2026

Qt's animation timer ticks every 16 ms whatever the display does. On the
S24's 120 Hz screen this gave uneven steps of 8, 16 and 24 ms. Any touch
or button also ended a running animation at once.

- `src/mobile/frameclock.*` calls back once per display refresh, from
  Android's Choreographer or a timer at the screen's refresh rate elsewhere.
- `src/mobile/cardstage.*` holds where the cards of a board are drawn. The
  game applies a move first. The stage then takes the cards from where they
  are visible, even in mid-flight, to where they belong. It never changes
  the game. A new variant supplies its layout, and `difference()` finds the
  moves if no card occurs twice.
- `src/mobile/motionstyle.h` has all durations, easing, spacing and
  highlight settings.
- Hints outline the source and destination, or the stock button for a deal.
  No card moves. A touch, another hint or any move clears them.

SurfaceFlinger's intervals between presented frames on the S24 at 120 Hz.
Both builds used `-O3`. The figures are single runs.

| Test | Frames 8 ms apart, before | After |
| --- | ---: | ---: |
| Undo and redo a dealt row | 25% | 98% |
| Rapid undo and redo | 82% | 99% |
| Undo and redo a long stack | not measured | 96% |
| Undo and redo a completed run | not measured | 98% |
| Drags while the solver may run, four suits | not measured | 98–99% |
| Klondike stock taps, FreeCell drags | not measured | 97% |

The interface test plays a whole deal forward and back with interruptions.
It checks that the first frame of a move from rest equals the previous
picture, and that partial repaints leave nothing behind.
