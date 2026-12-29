#!/usr/bin/env bash
# Run from any directory after idf.py reconfigure. Pass 'smoke' to test LVGL alone.
set -euo pipefail
cd "$(dirname "$0")/../.."
exec make --no-print-directory -j2 -s -f tests/screen/Makefile "${1:-run}"
