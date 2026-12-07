#include <errno.h>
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

static int split_pipes(char *buf, char **fields, int max_fields) {
    int count = 0;
    char *cur = buf;
    fields[count++] = cur;

    while (*cur != '\0') {
        if (*cur == '|') {
            *cur = '\0';
            if (count >= max_fields) {
                return -1;
            }
            fields[count++] = cur + 1;
        }
        cur++;
    }
    return count;
}

static int parse_i64(const char *s, int64_t *out) {
    if (!s || *s == '\0') return 0;
    errno = 0;
    char *endptr = NULL;
    long long v = strtoll(s, &endptr, 10);
    if (errno != 0 || endptr == s || *endptr != '\0') return 0;
    *out = (int64_t)v;
    return 1;
}

static void handle_assert(const char *rest) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", rest);

    char *f[4];
    int n = split_pipes(buf, f, 4);
    if (n != 4 || f[0][0] == '\0' || f[1][0] == '\0' || f[2][0] == '\0' || f[3][0] == '\0') {
        printf("ERR|BAD_ASSERT_FORMAT\n");
        return;
    }
    if (strlen(f[1]) >= MAX_SRC || strlen(f[2]) >= MAX_KEY || strlen(f[3]) >= MAX_VAL) {
        printf("ERR|FIELD_TOO_LONG\n");
        return;
    }
    if (g_count >= MAX_RECORDS) {
        printf("ERR|CAPACITY_FULL\n");
        return;
    }

    int64_t ts = 0;
    if (!parse_i64(f[0], &ts)) {
        printf("ERR|BAD_TS\n");
        return;
    }

    Assertion *rec = &g_records[g_count];
    rec->ts = ts;
    snprintf(rec->src, sizeof(rec->src), "%s", f[1]);
    snprintf(rec->key, sizeof(rec->key), "%s", f[2]);
    snprintf(rec->val, sizeof(rec->val), "%s", f[3]);
    rec->seq = g_count;
    g_count++;

    qsort(g_records, g_count, sizeof(Assertion), cmp_assertions);
    printf("OK|ASSERTED|%s|%lld\n", rec->key, (long long)rec->ts);
}

static void eval_key_up_to(const char *mode, const char *key, int has_limit, int64_t target_ts) {
    int found = 0;
    int64_t best_ts = 0;
    const char *first_val = NULL;
    const Assertion *winner = NULL;
    int conflict = 0;

    for (size_t i = 0; i < g_count; i++) {
        if (strcmp(g_records[i].key, key) != 0) continue;
        if (has_limit && g_records[i].ts > target_ts) continue;

        if (!found || g_records[i].ts > best_ts) {
            found = 1;
            best_ts = g_records[i].ts;
            first_val = g_records[i].val;
            winner = &g_records[i];
            conflict = 0;
        } else if (g_records[i].ts == best_ts) {
            if (first_val && strcmp(g_records[i].val, first_val) != 0) {
                conflict = 1;
            }
            winner = &g_records[i];
        }
    }

    if (!found || !winner) {
        if (has_limit) {
            printf("MISS|%s|%s|%lld\n", mode, key, (long long)target_ts);
        } else {
            printf("MISS|%s|%s\n", mode, key);
        }
        return;
    }

    if (conflict) {
        printf("CONFLICT|%s|%s|%lld|%s\n", mode, key, (long long)winner->ts, winner->val);
        return;
    }

    printf("OK|%s|%s|%lld|%s|%s\n", mode, key, (long long)winner->ts, winner->src, winner->val);
}

static void handle_query_edge(const char *rest) {
    if (!rest || *rest == '\0' || strchr(rest, '|') != NULL) {
        printf("ERR|BAD_Q_FORMAT\n");
        return;
    }
    eval_key_up_to("Q", rest, 0, 0);
}

static void handle_query_at(const char *rest) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", rest);

    char *f[2];
    int n = split_pipes(buf, f, 2);
    if (n != 2 || f[0][0] == '\0' || f[1][0] == '\0') {
        printf("ERR|BAD_V_FORMAT\n");
        return;
    }

    int64_t target_ts = 0;
    if (!parse_i64(f[1], &target_ts)) {
        printf("ERR|BAD_TS\n");
        return;
    }

    eval_key_up_to("V", f[0], 1, target_ts);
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
