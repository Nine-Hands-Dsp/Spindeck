#!/bin/bash
# Compilation de Spindeck (VST3 + AU) sous macOS - NINE HANDS | DSP
#   ./build_macos.sh           -> dist/Spindeck.vst3 et dist/Spindeck.component
#   ./build_macos.sh install   -> installe aussi dans ~/Library/Audio/Plug-Ins
set -e
cd "$(dirname "$0")"
command -v cmake >/dev/null || { echo "CMake introuvable : installe-le (https://cmake.org/download ou brew install cmake)."; exit 1; }
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
A=build/Spindeck_artefacts/Release
[ -d "$A/VST3" ] || A=build/Spindeck_artefacts
rm -rf dist && mkdir -p dist
cp -R "$A/VST3/Spindeck.vst3" dist/
cp -R "$A/AU/Spindeck.component" dist/ 2>/dev/null || true
cp -R "$A/Standalone/Spindeck.app" dist/ 2>/dev/null || true
for p in dist/*; do codesign --force --deep -s - "$p" >/dev/null 2>&1 || true; done
echo "Compilation terminee : dist/"
if [ "$1" = "install" ]; then
  mkdir -p ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/Components
  rm -rf ~/Library/Audio/Plug-Ins/VST3/Spindeck.vst3 ~/Library/Audio/Plug-Ins/Components/Spindeck.component
  cp -R dist/Spindeck.vst3 ~/Library/Audio/Plug-Ins/VST3/
  [ -d dist/Spindeck.component ] && cp -R dist/Spindeck.component ~/Library/Audio/Plug-Ins/Components/
  echo "Installe dans ~/Library/Audio/Plug-Ins"
fi
