#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
static double now_ns(void) {
    static LARGE_INTEGER freq;
    static int init = 0;
    LARGE_INTEGER cnt;
    if (!init) {
        QueryPerformanceFrequency(&freq);
        init = 1;
    }
    QueryPerformanceCounter(&cnt);
    return (double)cnt.QuadPart * 1e9 / (double)freq.QuadPart;
}
#else
static double now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
#endif

typedef struct {
    int total;
    size_t row;
} Student;

typedef struct {
    int max_total;
    size_t start;
    size_t end;
} IndexEntry;

static volatile size_t sink = 0;

static int cmp_int(int a, int b, unsigned long long* cnt) {
    (*cnt)++;
    return (a > b) - (a < b);
}

static int cmp_student(const void* a, const void* b) {
    int x = ((const Student*)a)->total;
    int y = ((const Student*)b)->total;
    return (x > y) - (x < y);
}

static size_t binary_search_all(const Student* arr, size_t n, int key, unsigned long long* cnt) {
    size_t l = 0, r = n;
    while (l < r) {
        size_t mid = l + (r - l) / 2;
        int d = cmp_int(arr[mid].total, key, cnt);
        if (d < 0) {
            l = mid + 1;
        }
        else if (d > 0) {
            r = mid;
        }
        else {
            size_t s = mid, e = mid + 1;
            while (s > 0 && cmp_int(arr[s - 1].total, key, cnt) == 0) s--;
            while (e < n && cmp_int(arr[e].total, key, cnt) == 0) e++;
            return e - s;
        }
    }
    return 0;
}

static size_t interpolation_search_all(const Student* arr, size_t n, int key, unsigned long long* cnt) {
    if (n == 0) return 0;
    size_t l = 0, r = n - 1;
    while (l <= r) {
        int low_val = arr[l].total;
        int high_val = arr[r].total;
        int c_low = cmp_int(key, low_val, cnt);
        if (c_low < 0) return 0;
        int c_high = cmp_int(key, high_val, cnt);
        if (c_high > 0) return 0;

        size_t pos;
        if (low_val == high_val) {
            pos = l;
        }
        else {
            pos = l + (size_t)(((double)(key - low_val) * (double)(r - l)) / (double)(high_val - low_val));
            if (pos < l) pos = l;
            if (pos > r) pos = r;
        }

        int d = cmp_int(arr[pos].total, key, cnt);
        if (d < 0) {
            if (pos == r) break;
            l = pos + 1;
        }
        else if (d > 0) {
            if (pos == 0 || pos == l) break;
            r = pos - 1;
        }
        else {
            size_t s = pos, e = pos + 1;
            while (s > 0 && cmp_int(arr[s - 1].total, key, cnt) == 0) s--;
            while (e < n && cmp_int(arr[e].total, key, cnt) == 0) e++;
            return e - s;
        }
    }
    return 0;
}

static void build_index(const Student* arr, size_t n, IndexEntry* idx, size_t m) {
    size_t start = 0;
    for (size_t i = 0; i < m; i++) {
        size_t end = start + (n / m) + (i < (n % m) ? 1 : 0);
        idx[i].max_total = arr[end - 1].total;
        idx[i].start = start;
        idx[i].end = end;
        start = end;
    }
}

static size_t indexed_search_all(const Student* arr, const IndexEntry* idx, size_t m, int key, unsigned long long* idx_cnt, unsigned long long* blk_cnt) {
    size_t found = 0;
    for (size_t i = 0; i < m; i++) {
        int d = cmp_int(idx[i].max_total, key, idx_cnt);
        if (d < 0) continue;
        for (size_t j = idx[i].start; j < idx[i].end; j++) {
            int q = cmp_int(arr[j].total, key, blk_cnt);
            if (q > 0) return found;
            if (q == 0) found++;
        }
        if (d > 0) break;
    }
    return found;
}

static size_t parse_csv_line(char* line, char** fields, size_t max_fields) {
    size_t count = 0;
    char* p = line;
    char* w = line;
    while (*p && *p != '\r' && *p != '\n') {
        if (count >= max_fields) break;
        fields[count++] = w;
        if (*p == '"') {
            p++;
            while (*p && *p != '\r' && *p != '\n') {
                if (*p == '"') {
                    p++;
                    if (*p != '"') break;
                }
                *w++ = *p++;
            }
            while (*p && *p != ',' && *p != '\r' && *p != '\n') p++;
        }
        else {
            while (*p && *p != ',' && *p != '\r' && *p != '\n') {
                *w++ = *p++;
            }
        }
        if (*p == ',') {
            p++;
            *w++ = '\0';
            if (*p == '\0' || *p == '\r' || *p == '\n') {
                if (count < max_fields) fields[count++] = w;
                *w++ = '\0';
                break;
            }
        }
        else {
            *w++ = '\0';
            break;
        }
    }
    return count;
}

static void trim_spaces(char** s) {
    char* p = *s;
    while (*p == ' ' || *p == '\t') p++;
    size_t len = strlen(p);
    while (len > 0 && (p[len - 1] == ' ' || p[len - 1] == '\t')) {
        p[--len] = '\0';
    }
    *s = p;
}

int main(int argc, char** argv) {
    const char* filename = (argc >= 2) ? argv[1] : "students.csv";
    FILE* fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr, "Cannot open file: %s\n", filename);
        return 1;
    }

    char buf[8192];
    char* fields[128];
    if (!fgets(buf, sizeof(buf), fp)) {
        fclose(fp);
        return 1;
    }

    char* header = buf;
    if ((unsigned char)header[0] == 0xEF &&
        (unsigned char)header[1] == 0xBB &&
        (unsigned char)header[2] == 0xBF) {
        header += 3;
    }

    size_t nf = parse_csv_line(header, fields, 128);
    int col[3] = { -1, -1, -1 };
    const char* utf8_ko = "\xEA\xB5\xAD\xEC\x96\xB4";
    const char* utf8_en = "\xEC\x98\x81\xEC\x96\xB4";
    const char* utf8_ma = "\xEC\x88\x98\xED\x95\x99";
    const char* cp949_ko = "\xB1\xB9\xBE\xEE";
    const char* cp949_en = "\xBF\xB5\xBE\xEE";
    const char* cp949_ma = "\xBC\xF6\xC7\xD0";

    for (size_t i = 0; i < nf; i++) {
        trim_spaces(&fields[i]);
        if (strstr(fields[i], "KOREAN") || strstr(fields[i], "Korean") || strstr(fields[i], "korean") ||
            strstr(fields[i], utf8_ko) || strstr(fields[i], cp949_ko)) {
            col[0] = (int)i;
        }
        if (strstr(fields[i], "ENGLISH") || strstr(fields[i], "English") || strstr(fields[i], "english") ||
            strstr(fields[i], utf8_en) || strstr(fields[i], cp949_en)) {
            col[1] = (int)i;
        }
        if (strstr(fields[i], "MATH") || strstr(fields[i], "Math") || strstr(fields[i], "math") ||
            strstr(fields[i], utf8_ma) || strstr(fields[i], cp949_ma)) {
            col[2] = (int)i;
        }
    }

    if (col[0] < 0 || col[1] < 0 || col[2] < 0) {
        fprintf(stderr, "Header not found (Korean/English/Math)\n");
        fclose(fp);
        return 1;
    }

    size_t n = 0, cap = 1024, row = 1;
    Student* arr = (Student*)malloc(cap * sizeof(Student));
    if (!arr) {
        fclose(fp);
        return 1;
    }

    while (fgets(buf, sizeof(buf), fp)) {
        row++;
        if (buf[0] == '\r' || buf[0] == '\n' || buf[0] == '\0') continue;
        nf = parse_csv_line(buf, fields, 128);
        int sum = 0;
        int valid = 1;
        for (int j = 0; j < 3; j++) {
            if ((size_t)col[j] >= nf) {
                valid = 0;
                break;
            }
            trim_spaces(&fields[col[j]]);
            char* endp;
            long val = strtol(fields[col[j]], &endp, 10);
            if (endp == fields[col[j]] || *endp != '\0' || val < 0 || val > 100) {
                valid = 0;
                break;
            }
            sum += (int)val;
        }
        if (!valid) continue;

        if (n == cap) {
            cap *= 2;
            Student* tmp = (Student*)realloc(arr, cap * sizeof(Student));
            if (!tmp) {
                free(arr);
                fclose(fp);
                return 1;
            }
            arr = tmp;
        }
        arr[n].total = sum;
        arr[n].row = row;
        n++;
    }
    fclose(fp);

    if (n == 0) {
        fprintf(stderr, "No valid student records found.\n");
        free(arr);
        return 1;
    }

    qsort(arr, n, sizeof(Student), cmp_student);

    int freq[301] = { 0 };
    for (size_t i = 0; i < n; i++) {
        freq[arr[i].total]++;
    }

    int present[301], absent[301];
    size_t np = 0, na = 0;
    for (int k = 0; k <= 300; k++) {
        if (freq[k] > 0) {
            present[np++] = k;
        }
        else if (k > arr[0].total && k < arr[n - 1].total) {
            absent[na++] = k;
        }
    }

    int keys[30];
    size_t nk = 0;
    size_t nh = (np < 15) ? np : 15;
    for (size_t i = 0; i < nh; i++) {
        size_t idx = (nh == 1) ? 0 : (i * (np - 1)) / (nh - 1);
        keys[nk++] = present[idx];
    }
    size_t nm = (na < 13) ? na : 13;
    for (size_t i = 0; i < nm; i++) {
        size_t idx = (nm == 1) ? 0 : (i * (na - 1)) / (nm - 1);
        keys[nk++] = absent[idx];
    }
    keys[nk++] = arr[0].total - 1;
    keys[nk++] = arr[n - 1].total + 1;

    const int REPS = 5000;
    double total_calls = (double)REPS * (double)nk;

    unsigned long long bin_cnt = 0;
    double t0 = now_ns();
    for (int r = 0; r < REPS; r++) {
        for (size_t k = 0; k < nk; k++) {
            sink += binary_search_all(arr, n, keys[k], &bin_cnt);
        }
    }
    double bin_time = (now_ns() - t0) / total_calls;
    double bin_avg_cmp = (double)bin_cnt / total_calls;

    unsigned long long int_cnt = 0;
    t0 = now_ns();
    for (int r = 0; r < REPS; r++) {
        for (size_t k = 0; k < nk; k++) {
            sink += interpolation_search_all(arr, n, keys[k], &int_cnt);
        }
    }
    double int_time = (now_ns() - t0) / total_calls;
    double int_avg_cmp = (double)int_cnt / total_calls;

    printf("Loaded Students: %zu (Total Range: %d ~ %d, Keys: %zu, Reps: %d)\n\n",
        n, arr[0].total, arr[n - 1].total, nk, REPS);

    printf("[Experiment 1]\n");
    printf("%-22s %15s %15s\n", "Method", "Avg.Comparisons", "Avg.Time(ns)");
    printf("--------------------------------------------------------\n");
    printf("%-22s %15.3f %15.3f\n", "Binary Search", bin_avg_cmp, bin_time);
    printf("%-22s %15.3f %15.3f\n\n", "Interpolation Search", int_avg_cmp, int_time);
    printf("[Experiment 2]\n");
    printf("%-16s %15s %15s %13s %13s %15s\n",
        "Index Size (m)", "Avg.Comparisons", "Avg.Time(ns)", "Index Cmp", "Block Cmp", "Build Time(ns)");
    printf("---------------------------------------------------------------------------------------------\n");
    size_t m_list[] = { 1, 5, 10, 20, 50, 100, 200, 500, 1000 };
    size_t num_m = sizeof(m_list) / sizeof(m_list[0]);
    size_t best_m = 0;
    double best_time = 1e18;
    for (size_t i = 0; i < num_m; i++) {
        size_t m = m_list[i];
        if (m > n) break;
        IndexEntry* idx = (IndexEntry*)malloc(m * sizeof(IndexEntry));
        if (!idx) break;
        t0 = now_ns();
        for (int r = 0; r < REPS; r++) {
            build_index(arr, n, idx, m);
            sink += (size_t)idx[r % m].max_total;
        }
        double build_time = (now_ns() - t0) / (double)REPS;
        unsigned long long idx_cnt = 0, blk_cnt = 0;
        t0 = now_ns();
        for (int r = 0; r < REPS; r++) {
            for (size_t k = 0; k < nk; k++) {
                sink += indexed_search_all(arr, idx, m, keys[k], &idx_cnt, &blk_cnt);
            }
        }
        double search_time = (now_ns() - t0) / total_calls;
        double avg_idx_cmp = (double)idx_cnt / total_calls;
        double avg_blk_cmp = (double)blk_cnt / total_calls;
        double avg_tot_cmp = avg_idx_cmp + avg_blk_cmp;
        printf("%-16zu %15.3f %15.3f %13.3f %13.3f %15.3f\n",
            m, avg_tot_cmp, search_time, avg_idx_cmp, avg_blk_cmp, build_time);
        if (search_time < best_time) {
            best_time = search_time;
            best_m = m;
        }
        free(idx);
    }
    printf("\nBest Index Size : %zu\n", best_m);
    free(arr);
    return 0;
}
