#!/bin/sh
# Starts TALOS; the page is then at http://localhost:8080/talos/. Needs tools/get-sen.sh and a build before.
set -eu
cd "$(dirname "$0")"
sen=${SEN_DIR:-$(ls -d "$PWD"/.sen/sen-* | head -1)}
LD_LIBRARY_PATH="$sen/lib:$PWD/build/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" exec "$sen/bin/sen" run "${1:-config/talos.yaml}"
