#pragma once

#include <stddef.h>

typedef struct github_download github_download_t;

// Open the signed application asset for a previously checked stable release.
// The caller owns the stream and enforces the overall OTA deadline.
github_download_t *github_download_open(const char *version, size_t expected_size);
int github_download_read(github_download_t *stream, void *buffer, size_t length);
void github_download_close(github_download_t *stream);
