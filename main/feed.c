#include "feed.h"
#include "update_policy.h"

#include <stdio.h>
#include <string.h>
#include "cJSON.h"

static int digits(const char *s, int n)
{
    int number = 0;
    for (int i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return -1;
        number = number * 10 + s[i] - '0';
    }
    return number;
}

int64_t feed_utc(const char *iso)
{
    // The API emits UTC ISO timestamps, optionally with fractional seconds.
    // Avoid mktime() and process-wide TZ changes on the network task.
    if (!iso || strlen(iso) < 20 || iso[4] != '-' || iso[7] != '-' ||
        iso[10] != 'T' || iso[13] != ':' || iso[16] != ':') return 0;
    const char *suffix = iso + 19;
    if (*suffix == '.') {
        ++suffix;
        if (*suffix < '0' || *suffix > '9') return 0;
        while (*suffix >= '0' && *suffix <= '9') ++suffix;
    }
    if (strcmp(suffix, "Z") && strcmp(suffix, "+00:00")) return 0;

    int year = digits(iso, 4), month = digits(iso + 5, 2), day = digits(iso + 8, 2);
    int h = digits(iso + 11, 2), m = digits(iso + 14, 2), s = digits(iso + 17, 2);
    static const int before[] = {0,31,59,90,120,151,181,212,243,273,304,334,365};
    bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (year < 1970 || month < 1 || month > 12 || day < 1 ||
        day > before[month] - before[month - 1] + (leap && month == 2) ||
        h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) return 0;
    int y = year - 1; // 477 leap years through 1969 in the Gregorian calendar.
    int64_t days = (year - 1970) * 365 + (y / 4 - y / 100 + y / 400) - 477;
    days += before[month - 1] + (leap && month > 2) + day - 1;
    return days * 86400 + h * 3600 + m * 60 + s;
}

// Locate complete values without building a tree of historical data or text.
// Only a selected forecast field or one timeline event goes through cJSON.
typedef struct {
    const char *p, *end;
    size_t complexity;
} span_t;

static void whitespace(span_t *in)
{
    while (in->p < in->end && strchr(" \t\n\r", *in->p)) ++in->p;
}

static bool take(span_t *in, char ch)
{
    whitespace(in);
    if (in->p == in->end || *in->p != ch) return false;
    ++in->p;
    return true;
}

static bool value(span_t *in, span_t *part)
{
    whitespace(in);
    const char *begin = in->p;
    if (begin == in->end) return false;
    size_t depth = 0, complexity = 0;
    char closers[10];
    bool quoted = false;
    if (*begin != '{' && *begin != '[' && *begin != '"') {
        while (in->p < in->end && !strchr(",]} \t\r\n", *in->p)) ++in->p;
        if (begin == in->p) return false;
    } else {
        do {
            if (in->p == in->end) return false;
            char ch = *in->p++;
            if (quoted) {
                if (ch == '\\') {
                    if (in->p == in->end) return false;
                    // cJSON represents strings with a trailing NUL. A hidden suffix
                    // must not turn a different state into "reset_observed".
                    if (in->end - in->p >= 5 && !memcmp(in->p, "u0000", 5)) return false;
                    ++in->p;
                } else if (ch == '"') quoted = false;
            } else if (ch == '"') quoted = true;
            else if (ch == '{' || ch == '[') {
                if (depth == sizeof closers) return false;
                closers[depth++] = ch == '{' ? '}' : ']';
                ++complexity;
            } else if (ch == '}' || ch == ']') {
                if (!depth || ch != closers[--depth]) return false;
            } else if (ch == ',') ++complexity;
        } while (depth || quoted);
    }
    *part = (span_t){begin, in->p, complexity};
    return true;
}

static bool key(span_t *in, span_t *name)
{
    whitespace(in);
    return in->p < in->end && *in->p == '"' && value(in, name) && take(in, ':');
}

static bool named(span_t key, const char *name)
{
    size_t n = strlen(name);
    return (size_t)(key.end - key.p) == n + 2 && !memcmp(key.p + 1, name, n);
}

static cJSON *decode_bounded(span_t part, size_t bytes, size_t complexity)
{
    size_t size = (size_t)(part.end - part.p);
    if (size > bytes || part.complexity > complexity) return NULL;
    const char *end = NULL;
    cJSON *item = cJSON_ParseWithLengthOpts(part.p, size, &end, false);
    if (end == part.end) return item;
    cJSON_Delete(item);
    return NULL;
}

static cJSON *decode(span_t part)
{
    return decode_bounded(part, 4096, 96);
}

static const cJSON *field(const cJSON *object, const char *name)
{
    return cJSON_GetObjectItemCaseSensitive(object, name);
}

static bool equals(const cJSON *item, const char *text)
{
    return cJSON_IsString(item) && !strcmp(item->valuestring, text);
}

static int64_t timestamp(const cJSON *object, const char *name)
{
    return feed_utc(cJSON_GetStringValue(field(object, name)));
}

static int percent(const cJSON *item)
{
    if (!cJSON_IsNumber(item) || item->valuedouble != item->valueint ||
        item->valueint < 0 || item->valueint > 100) return -1;
    return item->valueint;
}

// Fold line breaks, controls, emoji and unsupported scripts to a single
// separator. Never split a Latin-1 character or scroll an empty label.
static void plain_text(post_t *post, const char *input)
{
    size_t n = 0;
    bool gap = false;
    const unsigned char *p = (const unsigned char *)input;
    while (p && *p) {
        const unsigned char *start = p;
        unsigned char ch = *p++;
        unsigned count = 1;
        if (ch >= 32 && ch < 127) {
            if (ch == ' ') { gap = true; continue; }
        } else if ((ch == 0xc2 || ch == 0xc3) && *p >= (ch == 0xc2 ? 0xa1 : 0x80) && *p < 0xc0) {
            ++p;
            count = 2;
        } else if (ch == 0xe2 && p[0] == 0x80 && p[1]) {
            unsigned char code = p[1];
            p += 2;
            if (code == 0x98 || code == 0x99) ch = '\'';
            else if (code == 0x9c || code == 0x9d) ch = '"';
            else if (code == 0x93 || code == 0x94) ch = '-';
            else if (code == 0xa6) { count = 3; start = (const unsigned char *)"..."; }
            else { gap = true; continue; }
        } else {
            gap = true;
            continue;
        }
        // Leave room for an ellipsis and terminator if more text follows.
        if (n + (gap && n) + count > sizeof(post->text) - 4) {
            memcpy(post->text + n, "...", 3);
            n += 3;
            break;
        }
        if (gap && n) post->text[n++] = ' ';
        gap = false;
        if (count == 1) post->text[n++] = ch;
        else { memcpy(post->text+n, start, count); n += count; }
    }
    post->text[n] = 0;
}

static const char *string(const cJSON *item, const char *name)
{
    return cJSON_GetStringValue(field(item, name));
}

static size_t release_asset(const cJSON *assets, const char *version, size_t capacity)
{
    char name[64], url[160];
    snprintf(name, sizeof name, "Codex-Desk-%s-OTA.bin", version);
    snprintf(url, sizeof url, "https://github.com/ldtnz/codex-desk/releases/download/v%s/%s",
             version, name);
    const cJSON *asset;
    cJSON_ArrayForEach(asset, assets) {
        const cJSON *size = field(asset, "size");
        if (equals(field(asset, "name"), name) && equals(field(asset, "state"), "uploaded") &&
            equals(field(asset, "browser_download_url"), url) && cJSON_IsNumber(size) &&
            size->valueint == size->valuedouble && size->valueint > 0 &&
            update_size(size->valueint, capacity)) return size->valueint;
    }
    return 0;
}

bool feed_release(const char *json, size_t length, const char *running,
                  size_t capacity, release_t *out)
{
    if (!json || !length || length > RELEASE_BYTES || memchr(json, 0, length)) return false;
    // Bound nesting before cJSON recurses. GitHub includes author and uploader
    // objects, so the complete document needs a larger budget than a feed item.
    span_t in = {json, json + length, 0}, part;
    if (!value(&in, &part)) return false;
    whitespace(&in);
    if (in.p != in.end) return false;
    cJSON *release = decode_bounded(part, RELEASE_BYTES, 256);
    if (!release) return false;
    const char *tag = string(release, "tag_name");
    const cJSON *assets = field(release, "assets");
    uint32_t parts[3];
    size_t bytes = 0;
    if (cJSON_IsFalse(field(release, "draft")) && cJSON_IsFalse(field(release, "prerelease")) &&
        tag && *tag == 'v' && update_version(tag + 1, parts) && cJSON_IsArray(assets))
        bytes = release_asset(assets, tag + 1, capacity);
    // Pin the exact version and length, never a URL supplied by metadata.
    if (bytes) {
        *out = (release_t){0};
        if (update_newer(tag + 1, running)) {
            strcpy(out->version, tag + 1);
            out->size = bytes;
        }
    }
    cJSON_Delete(release);
    return bytes != 0;
}

static void read_post(const cJSON *item, post_t *post)
{
    *post = (post_t){0};
    const char *id = string(item, "tweet_id");
    if (!id) id = string(item, "id");
    if (id && *id && strlen(id) < sizeof(post->id) && strspn(id, "0123456789") == strlen(id))
        strcpy(post->id, id);
    plain_text(post, string(item, "full_text"));
    if (!*post->text) plain_text(post, string(item, "text"));
    if (!*post->text) plain_text(post, string(item, "tweet_text"));
    post->original = *post->text != 0;
    if (!post->original) plain_text(post, string(item, "summary"));
}

static void signal_info(const cJSON *signal, bool banked, forecast_t *f)
{
    int64_t at = timestamp(signal, "at");
    if (!at || (banked && (f->signal_at || !equals(field(signal, "reset_type"), "banked")))) return;
    f->signal_at = at;
    read_post(signal, &f->post);
    f->banked_signal = banked;
    const cJSON *window = field(signal, "window");
    f->target = timestamp(window, "target_at");
    if (!f->target) f->target = timestamp(window, "end_at");
    f->deadline = f->target && equals(field(window, "target_kind"), "deadline");
}

static bool forecast_fields(span_t in, bool outlook, forecast_t *f)
{
    if (!take(&in, '{')) return outlook && in.end - in.p == 4 && !memcmp(in.p, "null", 4);
    if (!take(&in, '}')) {
        do {
            span_t name, part;
            if (!key(&in, &name) || !value(&in, &part)) return false;
            if (!outlook && named(name, "reset_outlook")) {
                if (!forecast_fields(part, true, f)) return false;
                continue;
            }
            if (outlook ? !named(name, "display_signal")
                        : !(named(name, "updated_at") || named(name, "last_reset_at") ||
                            named(name, "probabilities") || named(name, "latest_alert") || named(name, "official_signal"))) continue;
            cJSON *item = decode(part);
            if (!item) return false;
            if (named(name, "updated_at")) f->updated = feed_utc(cJSON_GetStringValue(item));
            else if (named(name, "last_reset_at")) f->last_reset = feed_utc(cJSON_GetStringValue(item));
            else if (named(name, "probabilities")) {
                f->p24 = percent(field(item, "rounded_24h"));
                f->p48 = percent(field(item, "rounded_48h"));
            } else if (named(name, "latest_alert")) {
                if (equals(field(item, "kind"), "reset") && equals(field(item, "state"), "confirmed")) {
                    f->observed_at = timestamp(item, "observed_at");
                    f->source_at = timestamp(item, "source_at");
                    if (f->source_at && f->observed_at) read_post(item, &f->confirmed);
                }
            } else signal_info(item, outlook, f);
            cJSON_Delete(item);
        } while (take(&in, ','));
        if (!take(&in, '}')) return false;
    }
    whitespace(&in);
    return in.p == in.end;
}

bool feed_parse(const char *json, size_t length, forecast_t *out)
{
    if (!json || !out || !length || length > 32768 || memchr(json, 0, length)) return false;
    forecast_t f = {.p24 = -1, .p48 = -1};
    if (!forecast_fields((span_t){json, json + length, 0}, false, &f) ||
        !f.updated || f.p24 < 0 || f.p48 < 0) return false;
    *out = f;
    return true;
}

static void record_event(const cJSON *event, timeline_t *t)
{
    const cJSON *preview = field(event, "preview");
    const cJSON *group = field(event, "group");
    int64_t at = timestamp(event, "announced_at");
    bool global = equals(group, "reset") && equals(field(event, "scope"), "global");
    bool extra = equals(group, "credits");
    if (preview && !cJSON_IsFalse(preview)) {
        // Previews can supply copy for an exact signal, never reset evidence.
        if (cJSON_IsTrue(preview) && (global || extra) && at > t->preview_at) {
            t->preview_at = at;
            t->preview_extra = extra;
            read_post(event, &t->preview);
        }
        return;
    }
    if (global && equals(field(event, "announcement_state"), "announced")) {
        if (at > t->announced) {
            t->announced = at;
            read_post(event, &t->post);
        }
        if (at > t->observed && equals(field(event, "observation_result"), "reset_observed")) {
            t->observed = at;
            t->observed_at = timestamp(event, "observed_at");
        }
    } else if (extra && at && !t->banked_state) {
        const cJSON *state = field(event, "banked_state");
        if (equals(state, "announced")) t->banked_state = 1;
        else if (equals(state, "arriving")) t->banked_state = 2;
        else if (equals(state, "available")) t->banked_state = 3;
        if (t->banked_state) {
            t->banked_at = at;
            read_post(event, &t->banked);
        }
    }
}

bool feed_timeline(const char *prefix, size_t length, timeline_t *out)
{
    if (!prefix || !out || !length || length > 16384 || memchr(prefix, 0, length)) return false;
    span_t in = {prefix, prefix + length, 0};
    timeline_t t = {0};
    bool have_event = false;
    if (!take(&in, '{')) return false;
    do {
        span_t name, part;
        if (!key(&in, &name)) return false;
        if (named(name, "events")) {
            if (!take(&in, '[')) return false;
            do {
                if (!value(&in, &part)) {
                    if (in.p == in.end) break; // Partial last event is expected.
                    return false;
                }
                cJSON *event = decode(part);
                if (cJSON_IsObject(event)) {
                    record_event(event, &t);
                    have_event = true;
                }
                cJSON_Delete(event);
            } while (take(&in, ','));
            if (in.p != in.end && !take(&in, ']')) return false;
        } else {
            if (!value(&in, &part)) return false;
            if (named(name, "updated_at")) {
                cJSON *item = decode(part);
                t.updated = feed_utc(cJSON_GetStringValue(item));
                cJSON_Delete(item);
            }
        }
        if (have_event && t.updated) {
            *out = t;
            return true;
        }
    } while (take(&in, ','));
    return false;
}

bool feed_post(const char *prefix, size_t length, int64_t at, const char *id, post_t *out)
{
    if (!prefix || !out || !at || !length || length > 16384 || memchr(prefix, 0, length)) return false;
    span_t in = {prefix, prefix + length, 0};
    if (!take(&in, '{')) return false;
    do {
        span_t name, part;
        if (!key(&in, &name)) return false;
        if (!named(name, "tweets")) {
            if (!value(&in, &part)) return false;
            continue;
        }
        if (!take(&in, '[')) return false;
        do {
            if (!value(&in, &part)) return false; // Ignore an incomplete final tweet.
            cJSON *item = decode(part);
            if (!item) continue;
            const char *tweet_id = string(item, "id");
            bool matches = id && *id ? tweet_id && !strcmp(id, tweet_id)
                                     : timestamp(item, "at") == at;
            if (matches) {
                post_t post;
                read_post(item, &post);
                if (post.original) {
                    *out = post;
                    cJSON_Delete(item);
                    return true;
                }
            }
            cJSON_Delete(item);
        } while (take(&in, ','));
        return false;
    } while (take(&in, ','));
    return false;
}
