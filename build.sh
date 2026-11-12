#!/usr/bin/env bash
# One-command rebuild: configure, build plugin + tests, run tests, sign, install.
#   ./build.sh               build, test, install
#   ./build.sh --pluginval   ... and also run pluginval (strictness 10) if tools/pluginval exists
set -euo pipefail
cd "$(dirname "$0")"

NAME="AED MixCheck"
BUNDLE="build/AEDMixCheck_artefacts/Release/VST3/${NAME}.vst3"
DEST="$HOME/Library/Audio/Plug-Ins/VST3"

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build --config Release -j"$(sysctl -n hw.ncpu)"

echo "== Offline DSP tests"
./build/mixcheck_tests --results tests/results

[[ -x tools/venv/bin/python ]] && tools/venv/bin/python tests/plot_results.py || true

echo "== Signing (ad-hoc) and installing to $DEST"
codesign --force --deep -s - "$BUNDLE"
mkdir -p "$DEST"
rm -rf "$DEST/${NAME}.vst3"
cp -R "$BUNDLE" "$DEST/"

if [[ "${1:-}" == "--pluginval" && -x tools/pluginval/pluginval.app/Contents/MacOS/pluginval ]]; then
    echo "== pluginval (strictness 10)"
    tools/pluginval/pluginval.app/Contents/MacOS/pluginval --strictness-level 10 --validate-in-process \
        --timeout-ms 600000 "$DEST/${NAME}.vst3" | tee tests/results/pluginval_output.txt | tail -3
fi

echo "== Done. In Ableton: Options > Plug-Ins > Rescan (VST3 custom folder or system folder on)."
