#!/bin/bash
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only

# Builds the plugins from a committed copy of the source, tests them, and packs them with their
# licences. Runs on macOS (one download for Apple Silicon and Intel, macOS 12 and later), on Linux
# and on Windows (Git Bash, inside a Visual Studio x64 environment); see .github/workflows/build.yml.
#
#   tools/release/package.sh <git repository> <output folder> [<folder with fetched dependencies>]
#
# Give it the published repository: the AGPL wants the source of exactly these binaries. The build
# runs in a temporary folder and installs nothing. The third argument (e.g. build/_deps) saves downloading the pinned dependencies again.
set -euo pipefail

[ $# -ge 2 ] || { echo "usage: $0 <git repository> <output folder> [<_deps folder>]"; exit 2; }
mkdir -p "$2"
output=$(cd "$2" && pwd)
temporary=${RUNNER_TEMP:-${TMPDIR:-/tmp}}
here=$(cd "$(dirname "$0")" && pwd)
options=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DEBURKLANGLEVELER_BUILD_TOOLS=OFF -DEBURKLANGLEVELER_BUILD_PLUGIN=ON)
display=()
exe=

case $(uname -s) in
    Darwin)
        platform=macOS-universal
        options+=("-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0) ;;
    Linux)
        platform=Linux-x86_64
        options+=(-DCMAKE_C_COMPILER="${CC:-clang}" -DCMAKE_CXX_COMPILER="${CXX:-clang++}")
        if [ -z "${DISPLAY:-}" ]; then display=(xvfb-run -a); fi ;;
    MINGW*|MSYS*)
        platform=Windows-x64
        temporary=$(cygpath -m "$temporary")
        options+=(-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl)
        exe=.exe ;;
    *) echo "unknown system"; exit 2 ;;
esac

if [ $# -ge 3 ]; then
    deps=$(cd "$3" && pwd)
    options+=(-DFETCHCONTENT_SOURCE_DIR_JUCE="$deps/juce-src"
              -DFETCHCONTENT_SOURCE_DIR_CLAP-JUCE-EXTENSIONS="$deps/clap-juce-extensions-src"
              -DFETCHCONTENT_SOURCE_DIR_CATCH2="$deps/catch2-src")
fi

work=$(mktemp -d "$temporary/eburklangleveler.XXXXXX")
trap 'rm -rf "$work"' EXIT
git clone -q "$1" "$work/source"
commit=$(git -C "$work/source" rev-parse --short HEAD)
version=$(sed -nE 's/^project\(EburklangLeveler VERSION ([0-9.]+).*/\1/p' "$work/source/CMakeLists.txt")
name="EburklangLeveler-$version-$platform"
archive="$name.zip"
case $platform in Linux-*) archive="$name.tar.gz" ;; esac
[ ! -e "$output/$archive" ] || { echo "$output/$archive exists already"; exit 1; }

{ cmake -S "$work/source" -B "$work/build" "${options[@]}" && cmake --build "$work/build" -- -k 0; } > "$work/log" 2>&1 \
    || { "$here/ci_error.sh" "Build failed" "$work/log"; exit 1; }

# ${display[@]+...}: macOS's bash 3.2 calls an empty array unset.
on_display() { ${display[@]+"${display[@]}"} "$@"; }
on_display ctest --test-dir "$work/build" -j4 --output-on-failure > "$work/tests" 2>&1 \
    || { "$here/ci_error.sh" "Tests failed" "$work/tests"; exit 1; }
grep "tests passed" "$work/tests"
if [ $platform = macOS-universal ] && [ "$(uname -m)" = arm64 ] && arch -x86_64 /usr/bin/true 2>/dev/null; then
    for suite in EburklangLevelerDSPTests plugin/EburklangLevelerPluginTests; do
        echo "Intel $suite: $(arch -x86_64 "$work/build/Tests/$suite" | grep "All tests passed")"
    done
fi
if [ $platform = macOS-universal ]; then # the model at Tolerance 0 is still that of 0.1.0, bit for bit (docs/VALIDATION.md)
    python3 -I "$work/source/tools/validation/compare_versions.py" "$work/source" v0.1.0 HEAD > "$work/same" \
        || { cat "$work/same"; echo "the model differs from 0.1.0, or couldn't be compared"; exit 1; }
    echo "same output as 0.1.0: $(grep -E '"(samples_compared|non_identical_samples)"' "$work/same" | xargs)"
fi

# A picture of the panel, to compare the platforms' fonts by eye.
EBURKLANGLEVELER_SNAPSHOT="$work/panel.png" on_display "$work/build/Tests/plugin/EburklangLevelerPluginTests$exe" "[snapshot]" > /dev/null
cp "$work/panel.png" "$output/panel-$platform.png"

folder="$work/$name"
mkdir "$folder"
cp -R "$work/build/EburklangLeveler_artefacts/Release/VST3/Eburklang Leveler.vst3" "$folder/"
cp -R "$work/build/EburklangLeveler_artefacts/Release/CLAP/Eburklang Leveler.clap" "$folder/"
cp "$work/source"/{LICENSE,CREDITS,THIRD_PARTY_NOTICES}.md "$folder/"

case $platform in
    macOS-universal) needs="a Mac (Apple Silicon or Intel) with macOS 12 or later"; steps='1. In Finder, choose Go > Go to Folder and enter: ~/Library/Audio/Plug-Ins
2. Copy Eburklang Leveler.vst3 into the VST3 folder, and Eburklang Leveler.clap into the CLAP folder.
   You only need the format your host uses. Create the folder if it is not there.
3. Restart your host and let it scan for new plugins.

IF MACOS BLOCKS IT
Eburklang Leveler is not notarized by Apple, so macOS may refuse to open a downloaded copy the first time.
Click Done (not Move to Trash), open System Settings > Privacy & Security, click Open Anyway next to
Eburklang Leveler, and scan again in your host. Do this only for a copy from the address below.' ;;
    Windows-x64) needs="64-bit Windows 10 or later"; steps='1. Copy the whole Eburklang Leveler.vst3 folder to C:\Program Files\Common Files\VST3
2. Copy Eburklang Leveler.clap to C:\Program Files\Common Files\CLAP
   You only need the format your host uses. Create the folder if it is not there. Windows asks for
   administrator permission.
3. Restart your host and let it scan for new plugins.' ;;
    Linux-*) needs="64-bit Linux (x86-64) with glibc 2.35 or later, as in Ubuntu 22.04"; steps='1. Copy the whole Eburklang Leveler.vst3 folder to ~/.vst3
2. Copy Eburklang Leveler.clap to ~/.clap
   You only need the format your host uses. Create the folder if it is not there.
3. Restart your host and let it scan for new plugins.' ;;
esac
cat > "$folder/INSTALL.txt" <<TEXT
Eburklang Leveler $version
Optical levelling amplifier, VST3 and CLAP. Needs $needs.

An early version: it passes its tests, but has had no use in real projects yet. Please report what goes wrong at
https://github.com/Sengarion/EburklangLeveler/issues

INSTALL
$steps

UPGRADING FROM LUSTRE LEVELER OR ORLUME LEVELER
Eburklang Leveler was called Lustre Leveler up to version 0.1.0, and Orlume Leveler in 0.1.1. Hosts see all three as the
same plugin, so saved projects open with Eburklang Leveler, with their settings and automation. Don't keep an old one
installed: the host could load it instead.
1. Close your host.
2. Delete "Lustre Leveler.vst3", "Lustre Leveler.clap", "Orlume Leveler.vst3" and "Orlume Leveler.clap" (only these four,
   as far as you have them) from the folders above.
3. Install Eburklang Leveler as above and start your host. If it still shows an old name, or misses the plugin, let it
   scan all plugins again. In REAPER: Preferences > Plug-ins > VST (or CLAP) > Clear cache and re-scan.

UNINSTALL
Delete the two from the folders above.

LICENCE AND SOURCE
Free software under the GNU Affero General Public License, version 3 (LICENSE.md), without any warranty.
Source of this build: https://github.com/Sengarion/EburklangLeveler (commit $commit)
CREDITS.md and THIRD_PARTY_NOTICES.md list what it builds on.
TEXT

if grep -rqaF "$work" "$folder" || grep -rqaF "$HOME/" "$folder"; then
    echo "stopped: a path of this machine is in the plugins"; exit 1
fi

cd "$work"
case $platform in
    macOS-universal)
        for bundle in "$folder/Eburklang Leveler".{vst3,clap}; do
            codesign --verify --deep --strict "$bundle"
            [ "$(lipo -archs "$bundle/Contents/MacOS/Eburklang Leveler" | tr " " "\n" | sort | xargs)" = "arm64 x86_64" ]
        done
        ditto -c -k --norsrc --noextattr --keepParent "$folder" "$output/$archive" ;;
    Windows-*)
        [ -f "$folder/Eburklang Leveler.vst3/Contents/x86_64-win/Eburklang Leveler.vst3" ] || { echo "not built for $platform"; exit 1; }
        cmake -E tar cf "$archive" --format=zip "$name"; cp "$archive" "$output/" ;;
    Linux-*)
        [ -f "$folder/Eburklang Leveler.vst3/Contents/x86_64-linux/Eburklang Leveler.so" ] || { echo "not built for $platform"; exit 1; }
        tar czf "$output/$archive" "$name" ;;
esac
cd "$output"
# CMake's, because Git Bash on Windows has no shasum outside a login shell; tr: its line endings there.
cmake -E sha256sum "$archive" | tr -d "\r" | tee "$archive.sha256"
echo "built from commit $commit"
