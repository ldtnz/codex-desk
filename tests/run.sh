#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
json="${IDF_PATH:?Source ESP-IDF export.sh first}/components/json/cJSON"
mkdir -p .work
opts=(-I main -Wall -Wextra -Werror -pedantic -std=c11 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie)
cc "${opts[@]}" -I "$json" tests/feed_test.c main/feed.c "$json/cJSON.c" -lm -o .work/feed_test
cc "${opts[@]}" tests/watch_test.c main/watch.c -o .work/watch_test
cc "${opts[@]}" tests/poll_policy_test.c -o .work/poll_policy_test
cc "${opts[@]}" tests/orientation_test.c -o .work/orientation_test
cc "${opts[@]}" -DSETTINGS_VALIDATION_ONLY tests/portal_form_test.c main/settings.c -o .work/form_test
cc "${opts[@]}" -I tests/stubs tests/settings_test.c main/settings.c -o .work/settings_test
cc "${opts[@]}" tests/wifi_selection_test.c -o .work/wifi_selection_test
cc "${opts[@]}" tests/portal_dns_test.c -o .work/dns_test
TZ=Europe/Rome .work/feed_test "$@"
TZ=UTC .work/feed_test
.work/watch_test
.work/poll_policy_test
.work/orientation_test
.work/form_test
.work/dns_test
.work/settings_test
.work/wifi_selection_test
cc "${opts[@]}" tests/update_policy_test.c -o .work/update_policy_test
.work/update_policy_test
cc "${opts[@]}" tests/boot_button_test.c -o .work/boot_button_test
.work/boot_button_test
cc "${opts[@]}" -I tests/github tests/github_download_test.c main/github_download.c -o .work/github_download_test
.work/github_download_test
cc "${opts[@]}" -I tests/ota tests/ota_stream_test.c main/ota_stream.c -o .work/ota_stream_test
.work/ota_stream_test
node tests/ota_page_test.mjs
python -B tests/release_test.py
