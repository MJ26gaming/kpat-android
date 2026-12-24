# Building KPat Mobile

## Native Linux

The verified host is Fedora Asahi Remix 45 aarch64 with 16 KiB pages, GCC
16.2.1, CMake 4.3.0, Ninja 1.13.2 and Qt 6.11.2. The mobile target needs
Qt 6.9 or newer with Widgets and Concurrent. Enable Qt Test to run the
test suite. On Fedora, the relevant packages are `gcc-c++`, `cmake`,
`ninja-build` and `qt6-qtbase-devel`.

From the existing checkout:

```sh
cmake -S . -B build-mobile -G Ninja -DKPAT_BUILD_MOBILE=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-mobile --parallel 2
ctest --test-dir build-mobile --output-on-failure
build-mobile/src/mobile/kpat-mobile
```

In a sandbox where the default compiler cache is read-only, prefix build and
configure commands with `CCACHE_DISABLE=1` or point `CCACHE_DIR` to an ignored
writable build directory. Keep the mobile and KDE desktop configurations in
separate build directories.

To capture previews with isolated test data, use the measured Galaxy S24
configuration of 1080 × 2340 at 480 dpi. The Linux preview uses a 360 × 780
logical window and scale factor 3. Android system insets are tested on device.

```sh
mkdir -p build-mobile/previews
export XDG_DATA_HOME="$PWD/build-mobile/preview-data"
export XDG_CONFIG_HOME="$PWD/build-mobile/preview-config"
QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=3 build-mobile/src/mobile/kpat-mobile \
    --preview "$PWD/build-mobile/previews/portrait.png"
QT_QPA_PLATFORM=offscreen QT_SCALE_FACTOR=3 build-mobile/src/mobile/kpat-mobile \
    --landscape --preview "$PWD/build-mobile/previews/landscape.png"
unset XDG_DATA_HOME XDG_CONFIG_HOME
```

For the KDE desktop build, leave `KPAT_BUILD_MOBILE` off. The root
`CMakeLists.txt` lists the required KDE Frameworks 6 components, ECM,
KDEGames6, Qt Widgets/Svg/Test/Xml and Freecell Solver. The defaults also
require Black Hole Solitaire Solver and KF6DocTools. `-DBUILD_DOC=OFF` and
`-DWITH_BH_SOLVER=OFF` independently disable documentation and the Golf
solver. Run the desktop CTest suite from the desktop build directory.

## Android arm64-v8a on Asahi

The pinned configuration below cross-compiled QtBase and produced both
signed debug APKs on the Asahi Mac with the r31 host allocator workaround. Keep the SDK and Qt prefix
in user-owned directories. This checkout used the ignored `build-toolchain/`
directory. Use a shell with download access to the upstream repositories.
Check `free -h` and `df -h "$PWD"` before building Qt. Start with two compile
jobs and lower the count if memory pressure is high.

| Component | Pin and source |
| --- | --- |
| Host and target Qt | 6.11.2. Fedora aarch64 host Qt or same-version native QtBase, and QtBase built for `arm64-v8a`. [Qt source checksums](https://download.qt.io/archive/qt/6.11/6.11.2/submodules/qtbase-everywhere-src-6.11.2.tar.xz.mirrorlist) |
| CMake and Ninja | Native Fedora CMake 4.3.0 and Ninja 1.13.2 were available. Use the native host tools. |
| JDK | Eclipse Temurin 21, Linux aarch64. Reference release is 21.0.13.1+2. Verify the archive against the vendor checksum before extracting. [Adoptium releases](https://adoptium.net/temurin/releases/?arch=aarch64&os=linux&package=jdk&version=21) |
| NDK | r31 beta 1, revision `31.0.16996043-beta1`, Linux arm64. The native host support is early in this release. [Google downloads](https://developer.android.com/ndk/downloads), [NDK release archive and digest](https://github.com/android/ndk/wiki) |
| Android SDK | `platforms;android-36` and `build-tools;36.0.0`. Bootstrap with the Linux SDK command-line tools, archive `commandlinetools-linux-15859902_latest.zip`. [Google command-line tools](https://developer.android.com/studio#command-tools) |
| Native SDK replacements | Commit451 tag `platform-tools-36.0.0`, commit `58f06a2`. Verify the release digest file before replacing the four executable tools. [Pinned release and AOSP provenance](https://github.com/Commit451/android-arm-build-tools/releases/tag/platform-tools-36.0.0) |
| Gradle and AGP | Qt's wrapper is Gradle 9.3.1 and its template uses AGP 9.0.0. The wrapper runs on the native JDK. [Qt wrapper](https://github.com/qt/qtbase/blob/v6.11.2/src/3rdparty/gradle/gradle/wrapper/gradle-wrapper.properties), [Qt build template](https://github.com/qt/qtbase/blob/v6.11.2/src/android/templates/build.gradle), [Gradle checksums](https://gradle.org/release-checksums/) |
| ADB | Fedora `android-tools` 37.0.1 aarch64. It can be extracted from the verified Fedora RPM into a user prefix when its shared libraries are present. [Fedora package](https://packages.fedoraproject.org/pkgs/android-tools/android-tools/index.html) |

### Provision the SDK and check tools

Set these paths to the installed or intended locations. The commands below
assume each archive is staged in the downloads directory and the SDK prefix
is new.

```sh
export KPAT_TOOLCHAIN="${XDG_DATA_HOME:-$HOME/.local/share}/kpat-android"
export ANDROID_SDK_ROOT="$KPAT_TOOLCHAIN/sdk"
export ANDROID_HOME="$ANDROID_SDK_ROOT"
export JAVA_HOME="$KPAT_TOOLCHAIN/jdk-21"
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/31.0.16996043-beta1"
export KPAT_QT_HOST=/usr
export KPAT_QT_HOST_CMAKE_DIR=/usr/lib64/cmake
export KPAT_QT_ANDROID="$KPAT_TOOLCHAIN/qt-6.11.2-android-arm64"
export PATH="$JAVA_HOME/bin:$PATH"
mkdir -p "$KPAT_TOOLCHAIN/downloads" "$ANDROID_SDK_ROOT/cmdline-tools" "$ANDROID_SDK_ROOT/ndk"
```

1. Extract the verified ARM64 JDK so `$JAVA_HOME/bin/java` exists. Run
   `file -L "$JAVA_HOME/bin/java"` and `java -version`.
2. Verify the SDK command-line tools archive against Google's SDK
   repository metadata. SHA-1 for `commandlinetools-linux-15859902_latest.zip`
   is `040d3996a65543d22ec4bf73e4c37aa37a8d4af4`. Unzip into a staging directory and move its
   `cmdline-tools` directory to
   `$ANDROID_SDK_ROOT/cmdline-tools/15859902`. The `sdkmanager` launcher
   runs Java using this JDK. Review SDK license prompts locally and run:

   ```sh
   sdkmanager="$ANDROID_SDK_ROOT/cmdline-tools/15859902/bin/sdkmanager"
   "$sdkmanager" --sdk_root="$ANDROID_SDK_ROOT" --licenses
   "$sdkmanager" --sdk_root="$ANDROID_SDK_ROOT" "platforms;android-36" "build-tools;36.0.0"
   ```

3. Download `android-ndk-r31-beta1-linux-arm64.zip` from Google. Verify
   the published SHA-1 before extracting. Move the extracted
   `android-ndk-r31-beta1` directory to `$ANDROID_NDK_ROOT`. The side-by-side
   directory name must match the revision Gradle sees in
   `source.properties`.

   ```sh
   cd "$KPAT_TOOLCHAIN/downloads"
   printf '%s  %s\n' be1d2d5505fcee614bb81e43b77abf06b8751be3 \
       android-ndk-r31-beta1-linux-arm64.zip | sha1sum -c -
   unzip android-ndk-r31-beta1-linux-arm64.zip
   mv android-ndk-r31-beta1 "$ANDROID_NDK_ROOT"
   cat "$ANDROID_NDK_ROOT/source.properties"
   ndk_bin="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-arm64/bin"
   file -L "$ndk_bin"/{clang++,ld.lld,llvm-readobj}
   ```

   On Asahi's 16 KiB kernel, the distributed r31 beta 1 tools abort in
   jemalloc. From the checkout run `tools/android/fix-r31-host.sh
   "$ANDROID_NDK_ROOT"` before invoking Clang or configuring Qt. The script
   checks the original library, builds upstream jemalloc 5.1.0 with
   `LG_PAGE=14`, links it to the NDK's existing musl, and replaces only
   the host allocator inside the isolated SDK. It retains the original
   allocator for rollback. The host libc, target sysroot, LLVM tools and
   Android libraries remain the official archive versions. [NDK issue #2272](https://github.com/android/ndk/issues/2272)

4. In a separate staging directory download `SHA256SUMS` and the four
   standalone native binaries from the pinned Commit451 release. Verify each
   file against the release checksums, inspect its ELF architecture and
   dependencies, then install to this isolated SDK. Keep the SDK's
   apksigner JAR and launcher. [Commit451 build and compatibility notes](https://github.com/Commit451/android-arm-build-tools)

   ```sh
   sha256sum --check --ignore-missing SHA256SUMS
   file ./aapt2 ./aidl ./zipalign ./split-select
   for tool in aapt2 aidl zipalign split-select; do
       readelf -d "./$tool" | grep NEEDED
       install -m 0755 "./$tool" "$ANDROID_SDK_ROOT/build-tools/36.0.0/$tool"
   done
   "$ANDROID_SDK_ROOT/build-tools/36.0.0/aapt2" version
   ```

For a reproducible SDK setup with packages downloaded directly from
Google, verify the two archives against these entries from
[Google's SDK repository metadata](https://dl.google.com/android/repository/repository2-3.xml).
Extract `platform-36_r02.zip` and place its `android-36` directory under
`$ANDROID_SDK_ROOT/platforms/`. Extract `build-tools_r36_linux.zip` and
place its `android-16` directory at `$ANDROID_SDK_ROOT/build-tools/36.0.0`.
Then apply the verified Commit451 replacements.

```text
2c1a80dd4d9f7d0e6dd336ec603d9b5c55a6f576  platform-36_r02.zip
b0b6376977657e8ad9b969bacf4093601da2c6fb  build-tools_r36_linux.zip
```

No Google SDK platform-tools were needed to build the APKs. AGP emitted
a platform-tools license warning in this setup and still packaged both
apps. Use native Fedora ADB separately for deployment.

### Build QtBase for Android

Use the exact same Qt version on both sides of the cross-build. The verified
Fedora host package has `Qt6HostInfo` under `/usr/lib64/cmake` and native
`moc`, `rcc`, `uic`, and `androiddeployqt`. If the system host Qt is a
different version, build and install a native host QtBase 6.11.2 into a
separate prefix and point `KPAT_QT_HOST` to it. Include the host deployment
tool and run `file -L` on each generator before cross-configuring.
[Qt cross-compilation guide](https://doc.qt.io/qt-6/cross-compiling-qt.html)

```sh
cd "$KPAT_TOOLCHAIN/downloads"
qt_archive=qtbase-everywhere-src-6.11.2.tar.xz
printf '%s  %s\n' 5b2e00eccaf5a4d8c14134ffa0ea8dfd0a35ae1ffc7f8d87fa4305a1ed23cf22 \
    "$qt_archive" | sha256sum -c -
tar -xf "$qt_archive"
qt_source="$PWD/qtbase-everywhere-src-6.11.2"

mkdir -p "$KPAT_TOOLCHAIN/build-qt-android"
cd "$KPAT_TOOLCHAIN/build-qt-android"
"$qt_source/configure" -prefix "$KPAT_QT_ANDROID" -release -opensource \
    -confirm-license -nomake examples -nomake tests \
    -qt-host-path "$KPAT_QT_HOST" -android-abis arm64-v8a \
    -android-sdk "$ANDROID_SDK_ROOT" -android-ndk "$ANDROID_NDK_ROOT" \
    -- -DQT_HOST_PATH_CMAKE_DIR="$KPAT_QT_HOST_CMAKE_DIR"
cmake --build . --parallel 2
cmake --install .
```

Qt 6.11 documents NDK r27c, whose official Linux host is x86-64. The r31
native-host experiment builds QtBase and the app against the same NDK.
Check the generated Android deployment JSON for `ndk-host: linux-arm64`
and check the NDK path selected in Gradle's generated properties. Standalone
CMake 4.3's built-in Android discovery still hard-codes `linux-x86_64` for a
64-bit Linux host. Use the supplied NDK CMake toolchain via Qt's configure
and installed `qt-cmake`. If a wrapper or deployment tool resolves the
wrong directory, identify which layer filled in the host tag before patching
it. [Qt Android prerequisites](https://doc.qt.io/qt-6.11/android-configure-dev-environment.html), [QtBase toolchain selection](https://github.com/qt/qtbase/blob/v6.11.2/cmake/QtAutoDetectHelpers.cmake)

### Use prebuilt QtBase for the initial smoke test

Qt also publishes an Android arm64-v8a target archive. It contains Android
libraries and packaging templates. Use the same-version Fedora Qt host tools
for native execution. Download the QtBase archive and verify its paired
SHA-1 before extracting with `7z x` into the `KPAT_QT_ANDROID` prefix. This
was the Qt package used for the first verified APKs. [Qt Android target archives](https://download.qt.io/online/qtsdkrepository/all_os/android/qt6_6112/qt6_6112_arm64_v8a/qt.qt6.6112.android_arm64_v8a/)

```sh
qt_release=https://download.qt.io/online/qtsdkrepository/all_os/android/qt6_6112/qt6_6112_arm64_v8a/qt.qt6.6112.android_arm64_v8a
qt_archive=6.11.2-0-202608131018qtbase-MacOS-MacOS_14-Clang-Android-Android_ANY-ARM64.7z
curl -fsSLO "$qt_release/$qt_archive"
qt_sha1=$(curl -fsSL "$qt_release/$qt_archive.sha1")
printf '%s  %s\n' "$qt_sha1" "$qt_archive" | sha1sum -c -
7z x "-o$KPAT_QT_ANDROID" "$qt_archive"
```

Before the wrapper's first download, add Gradle's pinned checksum to the
installed Qt wrapper file under the Qt Android prefix. It is copied into
the generated Gradle project by `androiddeployqt`:

```sh
wrapper=$(find "$KPAT_QT_ANDROID" -name gradle-wrapper.properties -print -quit)
test -n "$wrapper"
grep -Fx 'distributionSha256Sum=b266d5ff6b90eada6dc3b20cb090e3731302e553a27c5d3e4df1f0d76beaff06' "$wrapper" ||
    printf '%s\n' 'distributionSha256Sum=b266d5ff6b90eada6dc3b20cb090e3731302e553a27c5d3e4df1f0d76beaff06' >> "$wrapper"
```

### Build, sign, and verify APKs

From the checkout, first isolate the toolchain with the standalone Widgets
application. Then build Spider with the same host tools.

```sh
tools/android/build-apk.sh smoke
tools/android/build-apk.sh app
```

The script checks native ELF tools, cross-links a C++ probe, builds Qt's
`apk` target and checks the Gradle debug signature using `apksigner`.
It also checks `zipalign -c -P 16 4` and the ABI and ELF load alignment
of every APK native library. It prints the verified APK path.
`KPAT_JOBS` overrides the default of two compiler jobs.
The `app` mode compiles the debug-signed package with `-O3`, since the
solver has a fixed time limit. Set `KPAT_CXX_FLAGS_DEBUG='-O0 -g'` for
source-level debugging.
Use a separate `KPAT_ANDROID_BUILD_DIR` for each mode when switching between
the prebuilt and locally installed Qt target kits. The ignored
`build-android-gradle` directory holds the Gradle cache and native
`aapt2FromMavenOverride`. This override matters because AGP resolves
its own aapt2 from Maven independently of the copy in SDK build-tools.
Keep this Gradle directory between builds to preserve debug signing identity.
[APK packaging](https://doc.qt.io/qt-6/android-building-projects-from-commandline.html), [Android 16 KiB compatibility](https://developer.android.com/guide/practices/page-sizes)

Signing with a release key is separate from the local debug milestone.
Qt documents the `QT_ANDROID_SIGN_APK` property and the
`QT_ANDROID_KEYSTORE_*` environment variables. Keep release credentials
and keystores outside the checkout. [Qt Android signing](https://doc.qt.io/qt-6/deployment-android.html)

### Deploy to an authorized device

Verify that `adb version` works and `file -L "$(command -v adb)"` reports
AArch64. For wireless debugging, enable Wireless debugging in Android
Developer options, use the pairing address from the pairing dialog, and
confirm the device appears as `device`. If mDNS discovery fails, use the
separate connection address from the main Wireless debugging screen.
[Android ADB wireless debugging](https://developer.android.com/tools/adb)

```sh
adb pair PHONE_IP:PAIRING_PORT
adb connect PHONE_IP:CONNECTION_PORT
adb devices -l
tools/android/deploy.sh auto /path/to/smoke-debug.apk build-device/smoke org.kde.kpat.widgetssmoke
tools/android/deploy.sh auto /path/to/app-debug.apk build-device/app
```

The script selects the only authorized wireless device in `auto` mode.
Supply a serial explicitly when several devices are attached. It updates
the app and captures app logcat, a screenshot, display configuration and
launch timing after verifying that KPat is the resumed activity. On device, check portrait and
landscape, cutouts and gesture navigation, touch targeting, then background
and stop the app and relaunch to confirm state and redo history survive.
