#include "feed.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#define UPDATED "\"updated_at\":\"2026-12-28T23:26:48.634Z\""
#define GLOBAL "\"group\":\"reset\",\"scope\":\"global\",\"announcement_state\":\"announced\""
#define PROBS "\"probabilities\":{\"rounded_24h\":11,\"rounded_48h\":20}"
#define EXTRA "\"reset_outlook\":{\"display_signal\":{\"reset_type\":\"banked\"," \
              "\"at\":\"2026-12-28T23:03:48Z\",\"window\":{\"end_at\":\"2026-12-29T00:00:00Z\"}}," \
              "\"last_opportunity\":{\"at\":\"2026-12-28T00:02:32Z\",\"types\":[\"global\",\"banked\"]}}"
#define PARSE(s) feed_parse(s, sizeof(s) - 1, &f)
#define TIMELINE(s) feed_timeline(s, sizeof(s) - 1, &t)

static void times(void)
{
    assert(feed_utc("1970-01-01T00:00:01Z") == 1);
    assert(feed_utc("2024-02-29T12:00:00Z") == 1709208000);
    assert(feed_utc("2026-12-28T23:26:48.634Z") == 1798500408);
    assert(feed_utc("2026-12-28T23:26:48+00:00") == 1798500408);
    assert(!feed_utc("2100-02-29T00:00:00Z"));
    assert(!feed_utc("2026-04-31T12:10:00Z"));
    assert(!feed_utc("2026-01-01T24:00:00Z"));
    assert(!feed_utc("2026-01-01T04:00:00.Z"));
    assert(!feed_utc("2026-01-01T04:00:00"));
    assert(!feed_utc(NULL));
}

static void forecasts(void)
{
    forecast_t f = {0};
    const char global[] = "{ " EXTRA "," UPDATED "," PROBS ","
        "\"last_reset_at\":\"2026-12-28T00:02:32Z\","
        "\"official_signal\":{\"at\":\"2026-12-28T23:03:48Z\","
        "\"window\":{\"target_kind\":\"deadline\",\"target_at\":\"2026-12-29T00:00:00Z\","
        "\"end_at\":\"2026-12-30T00:00:00Z\"}}}";
    assert(PARSE(global));
    assert(f.p24 == 11 && f.p48 == 20 && f.updated == 1798500408);
    assert(f.signal_at == 1798499028 && f.target == 1798502400 && f.deadline);
    assert(!f.banked_signal && f.last_reset == 1798416152);
    for (size_t n = 0; n < sizeof global - 1; ++n) {
        assert(!feed_parse(global, n, &f));
        assert(f.target == 1798502400);
    }
    assert(PARSE("{" UPDATED "," PROBS ",\"official_signal\":null," EXTRA "}"));
    assert(f.banked_signal && !f.deadline && f.target == 1798502400 && !f.last_reset);
    assert(PARSE("{" UPDATED "," PROBS ",\"official_signal\":null,"
                 "\"time_window\":{\"start_hour\":5,\"end_hour\":8},"
                 "\"reset_outlook\":{\"probabilities\":{\"rounded_24h\":70},"
                 "\"display_signal\":{\"at\":\"2026-12-28T23:03:48Z\",\"reset_type\":\"global\"}}}"));
    assert(f.p24 == 11 && !f.signal_at && !f.target && !f.last_reset && !f.observed_at);
    assert(PARSE("{" UPDATED "," PROBS ",\"latest_alert\":{\"kind\":\"reset\",\"state\":\"confirmed\",\"observed_at\":\"2026-12-28T00:02:32Z\"}}"));
    assert(f.observed_at == 1798416152);
    assert(PARSE("{" UPDATED "," PROBS ",\"latest_alert\":{\"kind\":\"reset\",\"state\":\"confirmed\"}}"));
    assert(!f.observed_at);
    assert(!PARSE("{" UPDATED "," PROBS "} garbage"));
    assert(!PARSE("{" UPDATED ",\"probabilities\":{\"rounded_24h\":101,\"rounded_48h\":2}}"));
    assert(!PARSE("{" UPDATED ",\"probabilities\":{\"rounded_24h\":1.5,\"rounded_48h\":2}}"));
    assert(!PARSE("{" PROBS "}"));
    assert(!PARSE("{" UPDATED "," PROBS ",\"unsafe\":[[[[[[[[[[[1]]]]]]]]]]]}"));
    assert(!feed_parse(global, 32769, &f));
}

static void events(void)
{
    timeline_t t = {0};
    const char events[] = "{\"meta\":{\"events\":[{\"group\":\"credits\"}]}," UPDATED ",\"events\":["
        "{" GLOBAL ",\"observation_result\":\"reset_observed\",\"announced_at\":\"2026-12-28T00:02:32Z\"},"
        "{\"summary\":\"ignore \\\"} ] [ {\\\"\",\"announced_at\":\"2026-12-28T23:03:48Z\"," GLOBAL "},"
        "{\"group\":\"reset\",\"scope\":\"global\",\"announcement_state\":\"none\","
        "\"announced_at\":\"2026-12-28T23:15:00Z\",\"observation_result\":\"reset_observed\"},"
        "{" GLOBAL ",\"announced_at\":\"2026-12-28T23:20:00Z\",\"preview\":true},"
        "{\"group\":\"credits\",\"banked_state\":\"unknown\",\"announced_at\":\"2026-12-28T23:10:00Z\"},"
        "{\"banked_state\":\"available\",\"announced_at\":\"2026-11-26T06:01:43Z\",\"group\":\"credits\"},"
        "{\"group\":\"credits\",\"banked_state\":\"announced\",\"announced_at\":\"2026-11-26T02:50:10Z\"}]}";
    size_t first_end = (size_t)(strstr(events, "},{\"summary\"") - events + 1);
    for (size_t n = 0; n < sizeof events; ++n) {
        assert(feed_timeline(events, n, &t) == (n >= first_end));
        if (n >= first_end) assert(t.observed == 1798416152);
    }
    assert(t.announced == 1798499028 && t.updated == 1798500408);
    assert(t.banked_state == 3 && t.banked_at == 1795672903);
    assert(TIMELINE("{\"events\":[{\"group\":\"credits\",\"banked_state\":\"arriving\","
                    "\"announced_at\":\"2026-11-26T06:01:43Z\"}]," UPDATED "}"));
    assert(t.banked_state == 2 && !t.announced && !t.observed);
    assert(TIMELINE("{" UPDATED ",\"events\":[{\"group\":\"credits\",\"banked_state\":\"announced\","
                    "\"announced_at\":\"2026-11-26T06:01:43Z\"},{\"partial"));
    assert(t.banked_state == 1 && t.banked_at == 1795672903);
    assert(!TIMELINE("{" UPDATED ",\"meta\":{\"events\":[{}]}}"));
    assert(!TIMELINE("{" UPDATED ",\"events\":[{\"unfinished\":[1,2,3"));
    assert(!TIMELINE("{" UPDATED ",\"events\":[]}"));
    assert(!feed_timeline(events, 16385, &t));
    assert(t.banked_state == 1);
}

static void posts(void)
{
    forecast_t f = {0};
    timeline_t t = {0};
    assert(PARSE("{" UPDATED "," PROBS ",\"official_signal\":{"
        "\"at\":\"2026-12-28T23:03:48Z\",\"tweet_id\":\"1234567890123456789\","
        "\"text\":\"  Hello\\n\\tcaf\\u00e9  \\u2014  \\u201cyes\\u201d \\u2026\\ud83d\\ude80 \","
        "\"summary\":\"shorter\"},\"latest_alert\":{\"kind\":\"reset\",\"state\":\"confirmed\","
        "\"source_at\":\"2026-12-28T00:02:32Z\",\"observed_at\":\"2026-12-28T00:03:40Z\","
        "\"id\":\"999\",\"summary\":\"earlier\"}}"));
    assert(f.post.original && !strcmp(f.post.id, "1234567890123456789"));
    assert(!strcmp(f.post.text, "Hello café - \"yes\" ..."));
    assert(!f.confirmed.original && !strcmp(f.confirmed.text, "earlier"));
    assert(f.source_at == 1798416152 && f.observed_at > f.source_at);
    assert(TIMELINE("{" UPDATED ",\"events\":["
        "{" GLOBAL ",\"announced_at\":\"2026-12-28T23:03:48Z\",\"preview\":true,"
        "\"summary\":\"hint\",\"id\":\"1234567890123456789\",\"observation_result\":\"reset_observed\"},"
        "{\"group\":\"credits\",\"banked_state\":\"available\",\"summary\":\"credit\","
        "\"announced_at\":\"2026-12-27T23:03:48Z\"},"
        "{" GLOBAL ",\"announced_at\":\"2026-12-28T00:02:32Z\",\"id\":\"999\",\"summary\":\"global\"}]}"));
    assert(!t.observed && t.announced == f.source_at && t.preview_at == f.signal_at && !t.preview_extra);
    assert(!strcmp(t.preview.id, f.post.id) && !strcmp(t.preview.text, "hint"));
    assert(!strcmp(t.banked.text, "credit") && !strcmp(t.post.text, "global"));
    assert(!t.preview.original && !t.post.original && !t.banked.original);
    const char body[] = "{\"meta\":{\"tweets\":[{\"id\":\"999\",\"text\":\"unrelated\"}]},\"tweets\":["
        "{\"id\":\"1234567890123456788\",\"at\":\"2026-12-28T23:03:48Z\",\"text\":\"different\"},"
        "{\"id\":\"999\",\"at\":\"2026-12-28T00:02:32Z\",\"text\":\"match\"},"
        "{\"id\":\"1234567890123456789\",\"at\":\"2026-12-28T23:03:48Z\",\"text\":\"correct\"}";
    post_t post = {.text="unchanged"};
    for (size_t n = 0; n < sizeof(body)-1; ++n) {
        assert(!feed_post(body, n, f.signal_at, f.post.id, &post));
        assert(!strcmp(post.text, "unchanged"));
    }
    assert(feed_post(body, sizeof(body)-1, f.signal_at, f.post.id, &post));
    assert(post.original && !strcmp(post.text, "correct"));
    assert(!feed_post(body, sizeof(body)-1, f.signal_at, "1234567890123456790", &post));
    assert(!feed_post(body, 16385, f.signal_at, f.post.id, &post));
    assert(feed_post(body, sizeof(body)-1, t.announced, NULL, &post));
    assert(!strcmp(post.text, "match") && !strcmp(post.id, "999"));
    const char bad_text[] = "{\"tweets\":[{\"id\":\"999\",\"text\":\"  \\u0000wrong\"}]}";
    assert(!feed_post(bad_text, sizeof(bad_text)-1, t.announced, "999", &post));
    assert(!strcmp(post.text, "match"));
    char large[1024];
    int size = snprintf(large, sizeof large, "{\"tweets\":[{\"id\":\"999\",\"text\":\"%0380dààà\"}]}", 1);
    assert(feed_post(large, size, t.announced, "999", &post));
    assert(strlen(post.text) == 383 && !strcmp(post.text+380,"..."));
}

static void releases(void)
{
    const char body[] =
        "{\"tag_name\":\"v1.10.0\",\"prerelease\":false,\"draft\":false,"
        "\"assets\":[{\"name\":\"Codex-Desk-1.10.0-USB.hex\"},"
        "{\"name\":\"Codex-Desk-1.10.0-OTA.bin\",\"state\":\"uploaded\",\"size\":1642496,"
        "\"browser_download_url\":\"https://github.com/ldtnz/codex-desk/releases/download/"
        "v1.10.0/Codex-Desk-1.10.0-OTA.bin\"}],\"body\":\"Release notes\"}\n";
    const size_t n = strlen(body), capacity = 0x270000;
    release_t next = {.version = "last", .size = 8192};
    for (size_t i = 0; i < n-1; i++)
        assert(!feed_release(body, i, "1.9.4", capacity, &next));
    assert(!feed_release(body, RELEASE_BYTES+1, "1.9.4", capacity, &next));
    assert(!feed_release(body, n, "1.9.4", 0x100000, &next));
    assert(!strcmp(next.version, "last") && next.size == 8192);

    const char *invalid[][2] = {
        {"\"prerelease\":false", "\"prerelease\":true "},
        {"\"draft\":false", "\"draft\":true "},
        {"v1.10.0", "v1.01.0"}, {"v1.10.0", "v1.10.x"},
        {"v1.10.0", "v1.10.1"}, {"v1.10.0", "V1.10.0"},
        {"uploaded", "starting"}, {"1642496", "1642497"},
        {"OTA.bin", "OTA.hex"}, {"github.com", "sample.com"},
        {"Release notes", "foo\\u0000test"}
    };
    for (size_t i=0; i < sizeof invalid / sizeof *invalid; i++) {
        char bad[sizeof body];
        memcpy(bad, body, sizeof body);
        char *pos = strstr(bad, invalid[i][0]);
        assert(pos && strlen(invalid[i][0]) == strlen(invalid[i][1]));
        memcpy(pos, invalid[i][1], strlen(invalid[i][1]));
        assert(!feed_release(bad, n, "1.9.4", capacity, &next));
        assert(!strcmp(next.version, "last") && next.size == 8192);
    }
    assert(feed_release(body, n, "1.9.4", capacity, &next) && !strcmp(next.version, "1.10.0") && next.size == 1642496);
    assert(feed_release(body, n, "1.10.0", capacity, &next) && !*next.version && !next.size);
    assert(feed_release(body, n, "2.0.0", capacity, &next) && !*next.version && !next.size);
}

// Optional local captures, in forecast / timeline / post feed order. Never fetch during tests.
static void samples(const char *forecast, const char *timeline, const char *tweets)
{
    char bytes[32769];
    forecast_t f;
    timeline_t t;
    FILE *file = fopen(forecast, "rb");
    assert(file);
    size_t length = fread(bytes, 1, sizeof bytes - 1, file);
    fclose(file);
    bytes[length] = 0;
    assert(feed_parse(bytes, length, &f));
    file = fopen(timeline, "rb");
    assert(file);
    length = fread(bytes, 1, 16384, file);
    fclose(file);
    assert(feed_timeline(bytes, length, &t));
    if (tweets) {
        file = fopen(tweets, "rb");
        assert(file);
        length = fread(bytes, 1, 16384, file);
        fclose(file);
        post_t p;
        bool matched = feed_post(bytes, length, f.signal_at, f.post.id, &p);
        if (!matched) matched = feed_post(bytes, length, t.announced, t.post.id, &p);
        assert(matched && p.original && *p.text);
        printf("Matched an original post (%zu bytes).\n", strlen(p.text));
    }
    printf("forecast %" PRId64 " %d/%d signal %" PRId64 " target %" PRId64
           " reset %" PRId64 " timeline %" PRId64 " announced %" PRId64
           " observed %" PRId64 " banked %" PRId64 " (%d)\n",
           f.updated, f.p24, f.p48, f.signal_at, f.target, f.last_reset, t.updated,
           t.announced, t.observed, t.banked_at, t.banked_state);
}

int main(int argc, char **argv)
{
    times();
    forecasts();
    events();
    posts();
    releases();
    if (argc >= 3) samples(argv[1], argv[2], argc >= 4 ? argv[3] : NULL);
    puts("feed OK");
    return 0;
}
