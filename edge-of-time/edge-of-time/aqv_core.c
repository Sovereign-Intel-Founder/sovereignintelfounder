#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_RECORDS 4096
#define MAX_SRC 64
#define MAX_KEY 128
#define MAX_VAL 256
#define MAX_LINE 1024

typedef struct {
    int64_t ts;
    char src[MAX_SRC];
    char key[MAX_KEY];
    char val[MAX_VAL];
    size_t seq;
} Assertion;

static Assertion g_records[MAX_RECORDS];
static size_t g_count = 0;

static int cmp_assertions(const void *a, const void *b) {
    const Assertion *x = (const Assertion *)a;
    const Assertion *y = (const Assertion *)b;
    if (x->ts < y->ts) return -1;
    if (x->ts > y->ts) return 1;
    int s = strcmp(x->src, y->src);
    if (s != 0) return s;
    if (x->seq < y->seq) return -1;
    if (x->seq > y->seq) return 1;
    return 0;
}

static void handle_assert(const char *rest) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", rest);

    char *p_ts = strtok(buf, "|");
    char *p_src = strtok(NULL, "|");
    char *p_key = strtok(NULL, "|");
    char *p_val = strtok(NULL, "|");
    char *p_extra = strtok(NULL, "|");

    if (!p_ts || !p_src || !p_key || !p_val || p_extra) {
        printf("ERR|BAD_ASSERT_FORMAT\n");
        return;
    }
    if (g_count >= MAX_RECORDS) {
        printf("ERR|CAPACITY_FULL\n");
        return;
    }

    char *endptr = NULL;
    long long ts_ll = strtoll(p_ts, &endptr, 10);
    if (endptr == p_ts || *endptr != '\0') {
        printf("ERR|BAD_TS\n");
        return;
    }

    Assertion *rec = &g_records[g_count];
    rec->ts = (int64_t)ts_ll;
    snprintf(rec->src, sizeof(rec->src), "%s", p_src);
    snprintf(rec->key, sizeof(rec->key), "%s", p_key);
    snprintf(rec->val, sizeof(rec->val), "%s", p_val);
    rec->seq = g_count;
    g_count++;

    qsort(g_records, g_count, sizeof(Assertion), cmp_assertions);
    printf("OK|ASSERTED|%s|%lld\n", rec->key, (long long)rec->ts);
}

static void handle_query_edge(const char *key) {
    const Assertion *latest = NULL;
    int conflict = 0;

    for (size_t i = 0; i < g_count; i++) {
        if (strcmp(g_records[i].key, key) != 0) continue;
        if (!latest) {
            latest = &g_records[i];
            conflict = 0;
        } else if (g_records[i].ts > latest->ts) {
            latest = &g_records[i];
            conflict = 0;
        } else if (g_records[i].ts == latest->ts) {
            if (strcmp(g_records[i].val, latest->val) != 0) {
                conflict = 1;
            }
            latest = &g_records[i];
        }
    }

    if (!latest) {
        printf("MISS|Q|%s\n", key);
        return;
    }
    if (conflict) {
        printf("CONFLICT|Q|%s|%lld|%s\n", key, (long long)latest->ts, latest->val);
        return;
    }
    printf("OK|Q|%s|%lld|%s|%s\n", key, (long long)latest->ts, latest->src, latest->val);
}

static void handle_query_at(const char *rest) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", rest);

    char *p_key = strtok(buf, "|");
    char *p_ts = strtok(NULL, "|");
    char *p_extra = strtok(NULL, "|");

    if (!p_key || !p_ts || p_extra) {
        printf("ERR|BAD_V_FORMAT\n");
        return;
    }

    char *endptr = NULL;
    long long target_ll = strtoll(p_ts, &endptr, 10);
    if (endptr == p_ts || *endptr != '\0') {
        printf("ERR|BAD_TS\n");
        return;
    }
    int64_t target_ts = (int64_t)target_ll;

    const Assertion *best = NULL;
    int conflict = 0;

    for (size_t i = 0; i < g_count; i++) {
        if (strcmp(g_records[i].key, p_key) != 0) continue;
        if (g_records[i].ts > target_ts) break;

        if (!best) {
            best = &g_records[i];
            conflict = 0;
        } else if (g_records[i].ts > best->ts) {
            best = &g_records[i];
            conflict = 0;
        } else if (g_records[i].ts == best->ts) {
            if (strcmp(g_records[i].val, best->val) != 0) {
                conflict = 1;
            }
            best = &g_records[i];
        }
    }

    if (!best) {
        printf("MISS|V|%s|%lld\n", p_key, (long long)target_ts);
        return;
    }
    if (conflict) {
        printf("CONFLICT|V|%s|%lld|%s\n", p_key, (long long)best->ts, best->val);
        return;
    }
    printf("OK|V|%s|%lld|%s|%s\n", p_key, (long long)best->ts, best->src, best->val);
}

int main(void) {
    char line[MAX_LINE];

    while (fgets(line, sizeof(line), stdin)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0) continue;

        if (strncmp(line, "A|", 2) == 0) {
            handle_assert(line + 2);
        } else if (strncmp(line, "Q|", 2) == 0) {
            handle_query_edge(line + 2);
        } else if (strncmp(line, "V|", 2) == 0) {
            handle_query_at(line + 2);
        } else {
            printf("ERR|UNKNOWN_CMD\n");
        }
    }

    return 0;
}
