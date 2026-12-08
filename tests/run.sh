#!/bin/sh
# Tests of the native build (run the SDK's tools/build.py first; SDK is the MPC Plugin SDK checkout).
#   preset_render: every program (4-note chord + mod wheel + aftertouch: level, NaN, CPU, WAVs),
#                  then a feature sweep of extreme settings (finite, audible, peak reported)
#   host_sim:      the SDK's MPC host simulator
set -e
cd "$(dirname "$0")/.."
SDK=${SDK:-../mpc-plugin-builder-sdk}
mkdir -p build/tests
g++ -std=c++17 -O2 -Wall -I"$SDK/framework" tests/preset_render.cpp -ldl -o build/tests/preset_render
./build/tests/preset_render build/native/form-4.so build/tests
"$SDK/.sdk-tools/host_sim" build/native/form-4.so test --seconds 3 --notes 48,55,60,64 --wav build/test.wav | tail -1
