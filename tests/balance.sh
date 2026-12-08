#!/bin/sh
# Level the programs: build, render every program (tests/run.sh writes build/levels.json),
# regenerate src/presets_gen.h with corrected Volume values, rebuild, render again.
set -e
cd "$(dirname "$0")/.."
SDK=${SDK:-../mpc-plugin-builder-sdk}
( cd "$SDK" && python3 tools/build.py "$OLDPWD" >/dev/null )
./tests/run.sh >/dev/null || true
python3 tools/make_presets.py
( cd "$SDK" && python3 tools/build.py "$OLDPWD" >/dev/null )
./tests/run.sh
