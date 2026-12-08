#!/usr/bin/env bash
# Builds the program, runs tests/demo.txt, and saves the session to
# tests/sample_output.txt for the final write-up and demonstration.
#
# Usage (from the project folder, on Linux or WSL):
#     bash tests/make_sample.sh

cd "$(dirname "$0")/.." || exit 1

make --quiet || exit 1
./project < tests/demo.txt > tests/sample_output.txt 2>&1
echo "Saved tests/sample_output.txt"
