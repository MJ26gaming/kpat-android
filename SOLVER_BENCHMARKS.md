# Spider search benchmarks

Measured on 23 December 2026 against KPat commit `77d82731ebed1aa3d0e4c285e50bc4bc7b8b4acc`.

**Recommendation.** Keep width 150 on the desktop. The mobile app tries
20, 40 and 75 first (see [Narrow widths first](#narrow-widths-first)). On the M1 Pro, four workers reduced mean
single-position latency from 186 to 76 ms compared with the new serial path.
Eight reached 68 ms with higher CPU use. On the Galaxy S24, use one worker
for background checks. Try width 300 after an inconclusive search when the
player asks for a solution. The wider pass can miss wins found at 150.

## Original search and profiling

`DealerScene` starts a background `SolverThread`. The original
`SpiderSolver2` expanded the entire beam sequentially on that thread.
It sorted all unique children and kept up to 150 per remaining stock count
(0 through 5). The seen set included discarded children. A path could have
229 moves including explicit collections. A singleton owned interned piles
and a raw pool of 45,000 decks, each with a 230-move array. Removing cards
used a static scratch array, and cancellation used a global volatile bool.

On Fedora Asahi Remix 45, M1 Pro (six performance and two efficiency cores,
16 GiB, 16 KiB pages), the benchmark used GCC 16.2.1, C++17, `-O3 -g
-fno-omit-frame-pointer` and Qt 6.11.2. No CPU pinning. The desktop Release
build used the existing Qt plus locally extracted Fedora development RPMs
under `build-solver/kde`, with documentation and optional Golf disabled.
No system installation was necessary.

Sampling one-suit face-down deals 1 and 2 with perf yielded 5,212 cycle
samples. About 35.5% were in the search loop including inlined hash table
work, 19.1% in chaos scoring, 8.7% in pile creation, 5.1% in memcpy,
4.9% in move generation and at least 6% in ranking and sorting. Allocation
and teardown also appeared prominently. Source-line attribution showed
expensive node traversal and rehashing. Move generation alone offered
limited headroom. A follow-up serial profile on deals 1–4 twice attributed
59% to the combined expansion and evaluation phase and 8% to group selection.
These are samples from different workloads. Cache misses were not measured directly.

### A correctness difference in the original

The old pile cache treated equal hashes as equal cards. Instrumenting deal 1
with one suit exposed a collision by depth 8. A hidden 9 and hidden King of
Spades shared a key with a hidden 8 and exposed Queen of Spades. Interning
could substitute cards and change subsequent moves. The new implementation
owns the actual cards on retained boards.

The harness builds two serial controls from the pinned source with
`git show`, without changing the checkout. `baseline` adapts the desktop
layout and result types, adds counters and omits the unused stop flag.
`exact` additionally compares pile lengths and bytes within equal hash keys.
Both use width 150, one worker and the original ranking, move pruning and
deck hashes. The name `exact` refers only to pile identity. Neither is an
exhaustive solver. Use the original only on controlled inputs, as it retains
the original allocation and collision limitations.

## Search design and ownership

* `src/patsolve/spidersearch.{h,cpp}` implements the C++17 search without
  Qt, scene pointers or Android dependencies. `spidersolver2.cpp` converts
  desktop piles and moves through the existing `SolverInterface`.
* Each solve owns its storage and a team of at most seven helpers. The
  existing calling thread participates. One worker starts no helper.
  Automatic selection uses up to four workers, leaving one logical CPU
  available where possible. Workers dynamically claim batches of 32 parents.
  They sleep at phase boundaries and are joined on return or error.
* Threads read a frozen beam and write separate batches. A child is
  scored from its parent's column summaries and updates only the columns
  its move changes. Column masks by top rank find the legal destinations.
  A candidate stores a parent index, step, hash and packed ranking key.
  Only survivors need boards, which hold all cards in one 104-byte array.
  Moves are kept by depth, and a win follows parent indices back to the
  root. Four-bit counts per rank track whether another column can accept
  a bottom card, including the case of repeated top ranks.
* Sixteen hash partitions each have a single writer per phase. Batches are
  consumed in parent order, so the first occurrence wins regardless of
  scheduling. Linear probing uses eight-byte keys. No lock is taken per
  child or hash insertion. All distinct keys are marked seen before pruning.
  Selection uses `nth_element` within each stock group and sorts the retained
  union with the original signed hash tie-breaker. A completed position
  has zero chaos and maximal readiness.
* The width range is 1–2000. A shared C++ memory resource charges vector
  capacities, including overlapping allocations during growth, for both
  beams, candidates, partitions and visited keys. The default is 192 MiB.
  Thread stacks, allocator overhead, the input, returned path and Qt objects
  are outside this budget. Peak RSS can differ. A retry releases the first
  pass's search storage and shares the original deadline.
* The caller polls cancellation between phases. The desktop stop flag is
  atomic and resets when taking a snapshot, before thread start. Scene
  changes invalidate queued results by generation. The scene waits before
  replacing or destroying a running solver. The mobile task owns a snapshot,
  cancels on position changes or teardown and rejects obsolete completions.
* A win carries a path. Only a blocked root with no legal transfer, stock or
  collection can yield `no_solution`. That check ignores heuristic pruning.
  A depleted beam or depth cutoff yields `unknown`. An explicit stop yields
  `cancelled`. Time, storage, invalid bounds, thread creation or allocation
  failures yield `limit`. Desktop maps these last two to `SearchAborted`
  and `MemoryLimitReached`. Only `unknown` qualifies for widening.

Desktop overrides are `KPAT_SPIDER_WORKERS` (0 automatic or 1–8),
`KPAT_SPIDER_WIDTH` (default 150) and `KPAT_SPIDER_RETRY_WIDTH` (default
0 disabled, otherwise greater than the first width). These settings do not
change saved games. The mobile adapter uses one worker, a 96 MiB search
budget and the existing four-second timeout. It tries widths 20, 40 and
75 before 150. **Find solution** enables the
300 retry and, if still unknown, the previous mobile heuristic for the
remaining time. That fallback retains its own 45,000 expansion limit and
does not use the C++ memory resource. Automatic checks skip both extra passes.

## Reproducing the measurements

Run from the repository root with Git history, Python 3, a C++17 toolchain,
pkg-config and Qt6Core. No display or device is required. The benchmark
uses this fork's Qt Core Spider model for numbered deals and independent
verification. The core test in `autotests/spidersearch.cpp` also builds in
the desktop tree without the mobile model.

```sh
tools/spider/build.sh baseline
tools/spider/build.sh exact
tools/spider/build.sh bench
b=build-solver/bench
$b --help
$b --deals 1,8,16-20 --suits 4 --workers 0 --repeat 3 --retry 300
$b --deals 24 --suits 3 --face-up --rows 2 --workers 6
python3 tools/spider/compare.py --repeat 1
perf record -o build-solver/original.perf -e cycles:u -F 997 \
    build-solver/baseline --deals 1-2 > build-solver/profile.csv
perf report -i build-solver/original.perf --stdio --sort srcline,symbol
```

The comparison script writes individual CSVs under
`build-solver/comparison` and checks optimized paths and counts against the
corrected serial control. It exits on any mismatch. Benchmark processes solve
one position at a time. Timings cover a search call including team startup,
teardown and optional retries. Generating the deal, replaying and printing
are outside the timer. CPU time sums process CPU across threads. RSS is
`ru_maxrss`, a process high-water mark in KiB. Run one deal per process for
isolated RSS. The reports below give the maximum over the indicated runs.
P95 is the nearest-rank percentile. Small samples are indicative.

The CSV includes the variant, starting stock rows consumed, run, requested
widths, effective workers, limits, attempts, status, wall and CPU milliseconds,
RSS, generated children, distinct seen keys, rejected duplicates, parents
expanded, depth, move count, path and cancellation delay. Counters cover
complete phases and accumulate across attempts. Depth is the last pass's
depth. The old loop can count a final empty expansion at depth 230.
Each path entry is `kind.from.to.index/` with kind 0 transfer, 1 deal or 2
collection. Index counts from the bottom. Every win must replay through
`Game::play`, validate stock order and explicit removals against automatic
collection, and end with eight completed runs. A mismatch fails the process.

### Expansion rewrite

Later on 23 December 2026, child scoring, board storage and ranking were
rewritten without changing the search. Face-down deals 1–100 at each suit
count, width 150 and one worker, gave the same paths, depths and counts
as the version before it on all 400 positions. Four benchmark processes
ran at once, so compare the columns with each other only.

| Suits | Before, mean ms | After, mean ms | Speedup |
|---|---:|---:|---:|
| 1 | 241.7 | 188.6 | 1.28× |
| 2 | 157.5 | 121.1 | 1.30× |
| 3 | 144.9 | 113.4 | 1.28× |
| 4 | 153.1 | 121.4 | 1.26× |

The measurements below, including the Galaxy S24 section, predate this
change. `MobileSpiderTest::searchCounts` pins the counts for one deal.

### Narrow widths first

```sh
$b --deals 1-100 --suits 4 --narrow 20,40,75
$b --deals 1-60 --rows 3 --suits 4 --narrow 20,40,75
```

Each width runs only if the one before it was inconclusive. One worker,
face-down deals 1–100, four benchmark processes at once. Length includes
collections.

| Suits | Wins, 150 | Wins, narrow first | Mean ms | P95 ms | Mean length |
|---|---:|---:|---:|---:|---:|
| 1 | 100 | 100 | 178.6 → 21.0 | 286.3 → 41.3 | 102 → 108 |
| 2 | 100 | 100 | 117.0 → 14.3 | 166.6 → 24.1 | 117 → 129 |
| 3 | 99 | 100 | 112.0 → 16.2 | 151.0 → 27.4 | 135 → 153 |
| 4 | 91 | 93 | 121.6 → 53.7 | 160.7 → 219.2 | 161 → 181 |

Positions that no width solves pay for all of them. After dealing three
rows of deals 1–60, two-suit means fell from 32.7 to 17.0 ms with 46 wins
instead of 42. Four-suit means rose from 29.6 to 44.8 ms, and the maximum
from 86 to 152 ms, with 13 wins instead of 10.

On the Galaxy S24, one worker, one process and one run per position, while
charging. The first four rows are face-down deals 1–15. The last two are
deals 1–30 after dealing three rows.

| Positions | Wins, 150 | Wins, narrow first | Mean ms | Max ms |
|---|---:|---:|---:|---:|
| 1 suit | 15 | 15 | 226.8 → 29.1 | 379.0 → 47.8 |
| 2 suits | 15 | 15 | 155.5 → 17.4 | 228.2 → 38.3 |
| 3 suits | 14 | 15 | 148.4 → 19.8 | 196.7 → 35.0 |
| 4 suits | 14 | 14 | 152.0 → 50.7 | 211.6 → 125.1 |
| 2 suits, 3 rows | 21 | 24 | 47.1 → 23.2 | 123.2 → 84.1 |
| 4 suits, 3 rows | 4 | 5 | 46.9 → 66.5 | 112.6 → 198.7 |

On four-suit deals 1–4 in the same session, the original search averaged
928.7 ms, width 150 184.7 ms and narrow first 37.5 ms. The original took
761.1 ms in the earlier session below, so do not compare times across
sessions. The expansion rewrite was not timed separately on the phone.

### Individual solve latency at width 150

One run of deals 1–4 face down and 1–2 face up at each of one through four
suits, 24 positions. All times are milliseconds. Speedup divides the new
one-worker mean by the row mean. Efficiency divides speedup by worker count.

| Search | Mean | Median | P95 | Mean CPU | Peak MiB | Wins | Speedup | Efficiency |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Original | 1002.3 | 643.5 | 3412.0 | 985.6 | 251.1 | 20 | — | — |
| Original with checked piles | 767.4 | 634.1 | 1747.0 | 749.5 | 150.3 | 24 | — | — |
| 1 worker | 186.2 | 177.6 | 334.1 | 180.5 | 59.5 | 24 | 1.00× | 100% |
| 2 workers | 110.7 | 106.7 | 181.8 | 195.8 | 58.1 | 24 | 1.68× | 84% |
| 4 workers | 76.5 | 73.2 | 115.3 | 220.0 | 64.4 | 24 | 2.44× | 61% |
| 6 workers | 69.5 | 66.5 | 102.5 | 246.1 | 67.0 | 24 | 2.68× | 45% |
| 8 workers | 67.7 | 63.5 | 95.2 | 256.3 | 70.7 | 24 | 2.75× | 34% |

All 120 optimized results agreed with the checked control on complete paths,
depth and state counts. Compared with the original, nine positions changed
counts. One-suit deals 1–3 and two-suit deal 1 went from unknown to won,
and four-suit deal 3 had a different winning path, all face down. No wins
were lost. On the 15 positions with identical paths and counts even in the
original, the means were 702.0 ms original, 179.8 ms new serial and 75.2 ms
at four workers. Most of the overall gain came from the serial changes.

### Width, difficulty and resource budgets

```sh
for s in 1 2 3 4; do
    $b --workers 4 --suits "$s" --deals 1-100 > "build-solver/range$s.csv"
done
for w in 150 300 500 1000 2000; do
    $b --workers 4 --suits 4 --deals 1-20 --width "$w" --memory 640 > "build-solver/wide$w.csv"
done
$b --workers 4 --suits 4 --deals 1-100 --width 300 > build-solver/range300.csv
$b --workers 4 --suits 4 --deals 1-100 --retry 300 > build-solver/rangeRetry.csv
for args in '1 150 0' '4 150 0' '4 300 0' '4 150 300'; do
    set -- $args
    $b --workers "$1" --width "$2" --retry "$3" --suits 4 --deals 1-100 \
        --ms 180 --memory 96 > "build-solver/budget$1-$2-$3.csv"
done
```

Face-down deals 1–100 per suit count at width 150, four workers and no
deadline produced 390 wins, 10 unknowns, zero losses and zero limits.

| Suits | Solved | Mean ms | Median ms | P95 ms | Peak MiB |
|---|---:|---:|---:|---:|---:|
| 1 | 100% | 88.5 | 87.6 | 121.9 | 67.2 |
| 2 | 100% | 65.1 | 62.8 | 86.4 | 42.2 |
| 3 | 99% | 67.3 | 68.1 | 84.2 | 41.8 |
| 4 | 91% | 75.4 | 75.1 | 96.6 | 39.2 |

Four-suit face-down deals 1–20, four workers with a 640 MiB ceiling to
allow the largest beams to finish. Width 300 recovered deals 8, 16 and 20.
None of the wider configurations lost a win in this small sample.

| Width | Wins | Mean ms | Median ms | P95 ms | Mean CPU ms | Peak MiB |
|---|---:|---:|---:|---:|---:|---:|
| 150 | 17 | 71.0 | 72.8 | 96.4 | 182.7 | 37.8 |
| 300 | 20 | 121.7 | 120.5 | 144.6 | 338.6 | 49.3 |
| 500 | 20 | 209.3 | 217.9 | 249.0 | 587.4 | 81.2 |
| 1000 | 20 | 444.1 | 463.2 | 518.3 | 1231.2 | 154.6 |
| 2000 | 20 | 961.9 | 952.1 | 1136.9 | 2656.2 | 280.8 |

On four-suit deals 1–100 at 192 MiB without a deadline, 300 solved
99 in 129.4 ms mean. It gained 8, 16, 20, 37, 47, 57, 62, 63 and 92 but
missed **94**, solved at depth 227 by 150. Retrying only the nine unknowns
solved 100 in 81.6 ms mean, 75.1 ms median, 113.2 ms P95 and 48.5 MiB peak.
This sample establishes a regression case and does not imply universal coverage.

The same 100 positions under identical **180 ms and 96 MiB** limits gave
the following results. Deadline checks are cooperative, so results near
the deadline can vary with scheduling.

| Workers | Width | Wins | Unknown | Limit | Mean ms | P95 ms | Peak MiB |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | 150 | 73 | 8 | 19 | 148.1 | 180.9 | 36.4 |
| 4 | 150 | 91 | 9 | 0 | 73.9 | 100.1 | 40.4 |
| 4 | 300 | 94 | 1 | 5 | 132.0 | 173.0 | 70.9 |
| 4 | 150 then 300 | 95 | 0 | 5 | 81.3 | 124.0 | 48.0 |

At this budget 300 lost deals 22, 24, 25, 64, 76 and 94 relative to four
workers at 150. Progressive search retained those wins and added 8, 62, 63
and 92. It ran out of time on 16, 20, 37, 47 and 57.

## Galaxy S24

SM-S921U1, SM8650, Android arm64-v8a, NDK r31 beta 1, native Linux ARM64
Clang, locally built Qt 6.11.2, `-O3`. The standalone benchmark ran from a
temporary directory via authorized wireless ADB, without installing an app.
Use the toolchain environment from BUILDING.md and an authorized device.

```sh
source build-toolchain/env.sh
export KPAT_QT_ANDROID="$PWD/build-toolchain/qt-from-source"
tools/spider/android.sh
adb devices -l
remote=$(adb shell mktemp -d /data/local/tmp/kpat-bench.XXXXXX | tr -d '\r')
adb push build-solver/android/{bench,baseline,*.so} "$remote/"
for w in 1 2 4 6 8 8 6 4 2 1; do
    adb shell "cd $remote && LD_LIBRARY_PATH=. ./bench --workers $w --suits 4 --deals 1-4"
done
adb shell "cd $remote && LD_LIBRARY_PATH=. ./baseline --suits 4 --deals 1-4"
adb shell "cd $remote && rm bench baseline libQt6Core_arm64-v8a.so libc++_shared.so"
adb shell rmdir "$remote"
```

Face-down four-suit deals 1–4, ascending then descending worker counts,
eight solves per optimized row and four for the original. All won. Every
optimized path and state count matched the Linux checked control.

| Search | Mean ms | Median ms | P95 ms | Mean CPU ms | Peak MiB |
|---|---:|---:|---:|---:|---:|
| Original | 761.1 | 813.4 | 1046.8 | 756.3 | 85.4 |
| 1 worker | 162.6 | 174.0 | 195.4 | 161.3 | 32.7 |
| 2 workers | 152.9 | 145.4 | 204.3 | 255.0 | 34.8 |
| 4 workers | 210.4 | 218.0 | 234.8 | 522.9 | 37.6 |
| 6 workers | 189.5 | 191.8 | 216.7 | 530.9 | 38.8 |
| 8 workers | 175.3 | 178.9 | 193.4 | 505.8 | 38.5 |

Two workers saved about 6% mean time but cost 58% more CPU time. The
battery sensor read 25.3°C before and 25.4°C after the short sweep.
This is insufficient to assess sustained throttling or energy use. Shell
scheduling can differ from a foreground app. The updated debug APK built
and passed signature, ARM64 and 16 KiB alignment checks. It was not
installed or launched. No app data was changed by the benchmark.

## Validation and remaining work

Both native desktop and mobile Release CTest configurations passed all
five registered tests each. The desktop command-line solver also reported
wins for Spider 1–3. The shared tests exercise a blocked tableau, legal
splits skipped by pruning, empty columns, collections, an already won game,
the pile collision, exact worker-count comparisons, widening, limits, and
20 cancel/join cycles overlapping an independent search. Mobile tests cover
stock, history, undo/redo while solving, widget teardown and session replay.

```sh
ctest --test-dir build-solver/desktop --output-on-failure
ctest --test-dir build-solver/mobile --output-on-failure
for n in 1 4 8; do
    $b --deals 1,4 --suits 2 --rows 1 --workers "$n" --repeat 2
    $b --deals 8,24 --suits 4 --rows 2 --workers "$n" --repeat 2
    $b --deals 2 --workers "$n" --repeat 30 --cancel 25
done
$b --deals 1 --suits 4 --workers 4 --repeat 150 > build-solver/stability.csv
```

The two-suit midgames won and both four-suit midgames were unknown.
Paths and counts matched across repetitions and worker counts.
At 1, 4 and 8 workers the median delay from the requested 25 ms stop to
return was 0.39, 0.46 and 0.41 ms, with all 90 under 1 ms. The S24 maximum
over ten one-worker checks at 30 ms was 1.25 ms. These measure deadline
overshoot including teardown. Large widths and rehashes can delay polling.
In 150 identical searches, the path was stable and process RSS high-water
was 23.1 MiB after 50 and 23.3 MiB after both 100 and 150 solves.

The shared Qt test passed under GCC ASan plus UBSan and separately TSan.
A plain TSan run reported a race at QtTest logger shutdown involving the
QtTest watchdog after all test functions passed. Running under GDB, which
disables that watchdog in Qt 6.11, passed without a suppression file.
A separate TSan benchmark without QtTest also passed two eight-worker
progressive searches, 30 cancellations and five forced memory limits.

```sh
# With the sanitizer runtimes available to the compiler and loader
out=build-solver
/usr/lib64/qt6/libexec/moc $(pkg-config --cflags Qt6Test) autotests/spidersearch.cpp -o "$out/spidersearch.moc"
for san in address,undefined thread; do
    g++ -std=c++17 -fPIC -O1 -g -pthread -fno-omit-frame-pointer \
        -fsanitize="$san" -fno-sanitize-recover=all -iquote "$out" -Isrc \
        autotests/spidersearch.cpp src/patsolve/spidersearch.cpp \
        $(pkg-config --cflags --libs Qt6Test) -o "$out/test-$san"
done
"$out/test-address,undefined"
TSAN_OPTIONS=halt_on_error=1 gdb --batch --return-child-result \
    -ex 'set disable-randomization off' -ex run "$out/test-thread"
CXXFLAGS='-O1 -fsanitize=thread' tools/spider/build.sh tsan
build-solver/tsan --workers 8 --suits 4 --deals 8 --retry 300 --repeat 2
```

The host needed a signed Fedora libtsan RPM extracted locally, with its
library directory on the link and loader paths. The core cross-compiled for
Android x86-64. No x86-64 runtime or Linux x86-64 build was tested.

The seen set deliberately retains the original 64-bit deck keys for
reproducible ranking. A collision may suppress a distinct path. It cannot
replace a pile or establish a loss. Future work should compare a separate
stronger identity key, measure rehash pauses at large widths, test steady
state power and UI frame times on the phone, and extend the replay corpus
before changing defaults. For upstream review, separate the portable
search and test, scene lifecycle changes, and mobile integration. The
benchmark's model adapter currently depends on this fork.
