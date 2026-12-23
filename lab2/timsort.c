#include "timsort.h"

typedef struct {
    size_t base, len;
} Run;

/* TimSort uses a minrun in [32, 64] for sufficiently large arrays. */
static size_t minrun(size_t n) {
    size_t r = 0;
    while (n >= 64) {
        r |= n & 1;
        n >>= 1;
    }
    return n + r;
}

/* Find a natural run; reverse strictly decreasing runs only.
   Keeping equal values in order makes the sort stable. */
static size_t count_run(int *a, size_t lo, size_t n) {
    if (lo + 1 == n) return 1;
    size_t hi = lo + 2;
    if (a[lo + 1] < a[lo]) {
        while (hi < n && a[hi] < a[hi - 1]) ++hi;
        for (size_t l = lo, r = hi - 1; l < r; ++l, --r) {
            int v = a[l]; a[l] = a[r]; a[r] = v;
        }
    } else {
        while (hi < n && a[hi] >= a[hi - 1]) ++hi;
    }
    return hi - lo;
}

/* Extend a short run using stable binary insertion sort. */
static void binary_insertion(int *a, size_t lo, size_t hi, size_t start) {
    for (size_t i = start; i < hi; ++i) {
        int value = a[i];
        size_t l = lo, r = i;
        while (l < r) {
            size_t m = l + (r - l) / 2;
            if (value < a[m]) r = m;
            else l = m + 1;
        }
        for (size_t j = i; j > l; --j) a[j] = a[j - 1];
        a[l] = value;
    }
}

static int before(int value, int key, int include_equal) {
    return value < key || (include_equal && value == key);
}

/* Galloping: exponential search, then binary search for the boundary.
   Return how many consecutive sorted elements precede key. */
static size_t gallop(const int *a, size_t n, int key, int include_equal) {
    if (n == 0 || !before(a[0], key, include_equal)) return 0;
    size_t lo = 1, hi = 1;
    while (hi < n && before(a[hi], key, include_equal)) {
        lo = hi + 1;
        if (hi > (n - 1) / 2) { hi = n; break; }
        hi *= 2;
    }
    while (lo < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (before(a[m], key, include_equal)) lo = m + 1;
        else hi = m;
    }
    return lo;
}

/* Stable merge; copy the left run into the corresponding scratch range.
   The right run can be read in place because the output never gets ahead. */
void merge_runs(int *a, int *tmp, size_t lo, size_t mid, size_t hi) {
    if (lo == mid || mid == hi || a[mid - 1] <= a[mid]) return;
    for (size_t i = lo; i < mid; ++i) tmp[i] = a[i];
    size_t i = lo, j = mid, k = lo;
    unsigned left_wins = 0, right_wins = 0;
    while (i < mid && j < hi) {
        if (tmp[i] <= a[j]) {
            a[k++] = tmp[i++];
            ++left_wins;
            right_wins = 0;
            if (left_wins == 7 && i < mid) {
                size_t end = i + gallop(tmp + i, mid - i, a[j], 1);
                while (i < end) a[k++] = tmp[i++];
                left_wins = 0;
            }
        } else {
            a[k++] = a[j++];
            ++right_wins;
            left_wins = 0;
            if (right_wins == 7 && j < hi) {
                size_t end = j + gallop(a + j, hi - j, tmp[i], 0);
                while (j < end) a[k++] = a[j++];
                right_wins = 0;
            }
        }
    }
    while (i < mid) a[k++] = tmp[i++];
    /* Remaining elements from the right run are already in place. */
}

static void merge_at(int *a, int *tmp, Run *runs, size_t *count, size_t i) {
    size_t mid = runs[i + 1].base;
    merge_runs(a, tmp, runs[i].base, mid, mid + runs[i + 1].len);
    runs[i].len += runs[i + 1].len;
    for (size_t j = i + 1; j + 1 < *count; ++j) runs[j] = runs[j + 1];
    --*count;
}

/* Maintain TimSort run-stack invariants, including the fourth run. */
static void collapse(int *a, int *tmp, Run *r, size_t *count) {
    while (*count > 1) {
        size_t i = *count - 2;
        if ((i > 0 && r[i - 1].len <= r[i].len + r[i + 1].len) ||
            (i > 1 && r[i - 2].len <= r[i - 1].len + r[i].len)) {
            if (r[i - 1].len < r[i + 1].len) --i;
        } else if (r[i].len > r[i + 1].len) {
            break;
        }
        merge_at(a, tmp, r, count, i);
    }
}

void timsort(int *a, int *tmp, size_t n) {
    if (n < 2) return;
    Run runs[128]; /* Sufficient for the supported maximum of 64M elements. */
    size_t count = 0, base = 0, min = minrun(n);
    while (base < n) {
        size_t len = count_run(a, base, n);
        if (len < min) {
            size_t extend = n - base < min ? n - base : min;
            binary_insertion(a, base, base + extend, base + len);
            len = extend;
        }
        runs[count++] = (Run){base, len};
        collapse(a, tmp, runs, &count);
        base += len;
    }
    while (count > 1) {
        size_t i = count - 2;
        if (i > 0 && runs[i - 1].len < runs[i + 1].len) --i;
        merge_at(a, tmp, runs, &count, i);
    }
}
