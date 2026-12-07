#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INITIAL_CAP 4096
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

static Assertion *g_records = NULL;
static size_t g_count = 0;
static size_t g_cap = 0;
static FILE *g_out_fp = NULL;

static int ensure_capacity(void) {
    if (g_count < g_cap) return 1;
    size_t next_cap = (g_cap == 0) ? INITIAL_CAP : g_cap * 2;
    Assertion *next = realloc(g_records, next_cap * sizeof(Assertion));
    if (!next) return 0;
    g_records = next;
    g_cap = next_cap;
    return 1;
}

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

static int apply_assert_record(const char *rest, int64_t *out_ts, char *out_key, size_t out_key_sz) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", rest);

    char *f[4];
    int n = split_pipes(buf, f, 4);
    if (n != 4 || f[0][0] == '\0' || f[1][0] == '\0' || f[2][0] == '\0' || f[3][0] == '\0') {
        return -1; /* BAD_ASSERT_FORMAT */
    }
    if (strlen(f[1]) >= MAX_SRC || strlen(f[2]) >= MAX_KEY || strlen(f[3]) >= MAX_VAL) {
        return -2; /* FIELD_TOO_LONG */
    }

    int64_t ts = 0;
    if (!parse_i64(f[0], &ts)) {
        return -3; /* BAD_TS */
    }

    if (!ensure_capacity()) {
        return -4; /* ALLOC_FAILED */
    }

    Assertion *rec = &g_records[g_count];
    rec->ts = ts;
    snprintf(rec->src, sizeof(rec->src), "%s", f[1]);
    snprintf(rec->key, sizeof(rec->key), "%s", f[2]);
    snprintf(rec->val, sizeof(rec->val), "%s", f[3]);
    rec->seq = g_count;
    g_count++;

    qsort(g_records, g_count, sizeof(Assertion), cmp_assertions);

    if (out_ts) *out_ts = ts;
    if (out_key && out_key_sz > 0) {
        snprintf(out_key, out_key_sz, "%s", rec->key);
    }
    return 0;
}

static void handle_assert(const char *rest) {
    int64_t ts = 0;
    char key[MAX_KEY];
    int rc = apply_assert_record(rest, &ts, key, sizeof(key));
    if (rc == -1) {
        printf("ERR|BAD_ASSERT_FORMAT\n");
        return;
    }
    if (rc == -2) {
        printf("ERR|FIELD_TOO_LONG\n");
        return;
    }
    if (rc == -3) {
        printf("ERR|BAD_TS\n");
        return;
    }
    if (rc != 0) {
        printf("ERR|ALLOC_FAILED\n");
        return;
    }

    if (g_out_fp) {
        fprintf(g_out_fp, "A|%s\n", rest);
        fflush(g_out_fp);
    }

    printf("OK|ASSERTED|%s|%lld\n", key, (long long)ts);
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

static void drain_rest_of_line(FILE *fp) {
    int ch;
    while ((ch = fgetc(fp)) != EOF) {
        if (ch == '\n') break;
    }
}

static int replay_file(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        fprintf(stderr, "ERR|OPEN_INPUT_FAILED|%s\n", path);
        return 1;
    }

    char line[MAX_LINE];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        int has_nl = (len > 0 && line[len - 1] == '\n');
        if (!has_nl && len == sizeof(line) - 1) {
            drain_rest_of_line(fp);
            fprintf(stderr, "ERR|REPLAY_LINE_TOO_LONG\n");
            fclose(fp);
            return 1;
        }
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0) continue;

        if (strncmp(line, "A|", 2) == 0) {
            if (apply_assert_record(line + 2, NULL, NULL, 0) != 0) {
                fprintf(stderr, "ERR|REPLAY_BAD_ASSERT|%s\n", line);
                fclose(fp);
                return 1;
            }
        }
    }

    fclose(fp);
    return 0;
}

static void process_stream(FILE *fp) {
    char line[MAX_LINE];

    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        int has_nl = (len > 0 && line[len - 1] == '\n');
        if (!has_nl && len == sizeof(line) - 1) {
            drain_rest_of_line(fp);
            printf("ERR|LINE_TOO_LONG\n");
            fflush(stdout);
            continue;
        }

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
        fflush(stdout);
    }
}

static void print_usage(void) {
    fprintf(stderr, "Usage: aqv_core [-i input_log] [-o output_log]\n");
}

int main(int argc, char **argv) {
    const char *in_path = NULL;
    const char *out_path = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-i") == 0 && i + 1 < argc) {
            in_path = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else {
            print_usage();
            free(g_records);
            return 2;
        }
    }

    if (in_path && replay_file(in_path) != 0) {
        free(g_records);
        return 1;
    }

    if (out_path) {
        g_out_fp = fopen(out_path, "a");
        if (!g_out_fp) {
            fprintf(stderr, "ERR|OPEN_OUTPUT_FAILED|%s\n", out_path);
            free(g_records);
            return 1;
        }
    }

    process_stream(stdin);

    if (g_out_fp) {
        fclose(g_out_fp);
    }
    free(g_records);
    return 0;
}
