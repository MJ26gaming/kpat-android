# KPat Mobile development

Use this checkout and preserve its KDE history. The active local port branch
is `mobile/asahi-spider`. Approval is required for pushes, releases,
system-wide installs, switching development machines, and GitHub Actions.

The primary machine is Fedora Asahi Remix on Apple Silicon. Prioritize
native Linux ARM64 host tools and Android `arm64-v8a` output. The host has
16 KiB pages. Check memory and disk before Qt builds and start with at most
two parallel compiler jobs. Keep SDKs, build trees, and keys outside version
control. Consult [BUILDING.md](BUILDING.md) for pinned inputs and shell commands
and [PORTING.md](PORTING.md) for verified results and blockers.

```sh
cmake -S . -B build-mobile -G Ninja -DKPAT_BUILD_MOBILE=ON
cmake --build build-mobile --parallel 2
ctest --test-dir build-mobile --output-on-failure
build-mobile/src/mobile/kpat-mobile
tools/android/build-apk.sh smoke
tools/android/build-apk.sh app
```

Mobile gameplay logic belongs in the Qt Core model. Route changes through
the same legality checks for the UI, solver and session replayer. Preserve
desktop deal numbering and the existing desktop CMake path. Keep touch,
rendering, dialogs, and lifecycle integration in the Widgets layer. Use
stable game IDs for save files and permit adding factories in the game list.
Make focused changes and retain upstream license notices.

A successful Linux build verifies the Linux target. Record APK compilation,
signature and alignment checks, installation, launch, and physical-device
tests individually.
