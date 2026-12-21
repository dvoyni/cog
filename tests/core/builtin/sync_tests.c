// Atomics, the mutex, and core.h's wait and wake.

// threads.h's nanosleep, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "test.h"

#include "cog.h"
#include "core/builtin/core.h"
#include "core/threads.h"

// ---- atomics

TEST(an_atomic_loads_what_was_stored_and_add_returns_the_old_value) {
    alignas(8) volatile uint64_t v = 0;
    core_api->atomic_store(&v, 40);
    CHECK_EQ_UINT(40, core_api->atomic_load(&v));
    CHECK_EQ_UINT(40, core_api->atomic_add(&v, 2));
    CHECK_EQ_UINT(42, core_api->atomic_load(&v));
}

TEST(a_matching_compare_and_swap_stores_the_new_value) {
    alignas(8) volatile uint64_t v = 5;
    CHECK(core_api->atomic_cas(&v, 5, 9));
    CHECK_EQ_UINT(9, core_api->atomic_load(&v));
}

TEST(a_compare_and_swap_that_does_not_match_fails_and_leaves_the_value) {
    alignas(8) volatile uint64_t v = 5;
    CHECK(!core_api->atomic_cas(&v, 4, 9));
    CHECK_EQ_UINT(5, core_api->atomic_load(&v));
}

TEST(an_atomic_given_null_or_a_misaligned_value_does_nothing_and_logs) {
    EXPECT_ERROR("core_api->atomic_add: p is NULL");
    EXPECT_ERROR("core_api->atomic_store: p (");
    alignas(8) volatile uint64_t words[2] = {};
    volatile uint64_t *misaligned = (volatile uint64_t *)((volatile char *)words + 4);
    CHECK_EQ_UINT(0, core_api->atomic_add(nullptr, 1));
    core_api->atomic_store(misaligned, 1);
    CHECK_EQ_UINT(0, words[0]);
    CHECK_EQ_UINT(0, words[1]);
}

#if !defined(__wasm__)
static alignas(8) volatile uint64_t total;

static void add_a_million(int) {
    for (int i = 0; i < 1000000; i++) core_api->atomic_add(&total, 1);
}
#endif

TEST(eight_threads_adding_one_a_million_times_reach_eight_million) {
#if defined(__wasm__)
    SKIP("no threads on the web");
#else
    total = 0;
    CHECK(run_threads(8, add_a_million));
    CHECK_EQ_UINT(8000000, core_api->atomic_load(&total));
#endif
}

// ---- the mutex

#ifdef COG_SINGLE_THREAD

TEST(in_single_thread_mode_lock_and_unlock_do_nothing_and_try_lock_succeeds) {
    cog_mutex mutex = {};
    core_api->mutex_lock(&mutex);
    core_api->mutex_lock(&mutex);
    CHECK_EQ_UINT(0, mutex.state);
    CHECK(core_api->mutex_try_lock(&mutex));
    core_api->mutex_unlock(&mutex);
    CHECK_EQ_UINT(0, mutex.state);
}

#else

TEST(try_lock_takes_a_free_mutex_and_finds_a_taken_one_taken_without_an_error) {
    EXPECT_ERROR("core_api->mutex_unlock: mutex is NULL");
    core_api->mutex_unlock(nullptr);
    cog_mutex mutex = {};
    CHECK(core_api->mutex_try_lock(&mutex));
    CHECK(!core_api->mutex_try_lock(&mutex));
    CHECK_EQ_STR("core_api->mutex_unlock: mutex is NULL", core_api->get_last_error());
    core_api->mutex_unlock(&mutex);
    CHECK(core_api->mutex_try_lock(&mutex));
    core_api->mutex_unlock(&mutex);
}

static cog_mutex counter_mutex;
static uint64_t counter;
constexpr int increments = 100000;

static void increment_under_the_mutex(int) {
    for (int i = 0; i < increments; i++) {
        core_api->mutex_lock(&counter_mutex);
        counter++;
        core_api->mutex_unlock(&counter_mutex);
    }
}

TEST(eight_threads_incrementing_under_a_zeroed_mutex_reach_the_exact_total) {
    counter_mutex = (cog_mutex){};
    counter = 0;
    CHECK(run_threads(8, increment_under_the_mutex));
    CHECK_EQ_UINT(8 * increments, counter);
    CHECK_EQ_UINT(0, counter_mutex.state);
}

static cog_mutex held;
static _Atomic int got_it;

// Thread 0 holds the mutex until thread 1, blocking on it, has marked it contended, as sync.c's 2, however long that
// takes.
static void hold_or_block(int index) {
    if (index == 0) {
        while (__atomic_load_n(&held.state, __ATOMIC_SEQ_CST) != 2) sleep_ms(1);
        CHECK(!got_it);
        core_api->mutex_unlock(&held);
    } else {
        core_api->mutex_lock(&held);
        got_it = 1;
        core_api->mutex_unlock(&held);
    }
}

TEST(a_blocked_locker_wakes_on_unlock) {
    held = (cog_mutex){};
    got_it = 0;
    core_api->mutex_lock(&held);
    CHECK(run_threads(2, hold_or_block));
    CHECK(got_it);
    CHECK_EQ_UINT(0, held.state);
}

#endif

TEST(a_null_mutex_does_nothing_and_logs) {
    EXPECT_ERROR("core_api->mutex_lock: mutex is NULL");
    EXPECT_ERROR("core_api->mutex_try_lock: mutex is NULL");
    EXPECT_ERROR("core_api->mutex_unlock: mutex is NULL");
    core_api->mutex_lock(nullptr);
    CHECK(!core_api->mutex_try_lock(nullptr));
    core_api->mutex_unlock(nullptr);
}

// ---- wait and wake

#if !defined(__wasm__)

TEST(a_wait_on_a_word_that_differs_returns_at_once) {
    volatile uint32_t word = 1;
    cog_wait(&word, 0);
    CHECK_EQ_UINT(1, word);
}

// Not when: a wait may also return early, for no reason.
TEST(a_timed_wait_on_an_unchanged_word_returns) {
    volatile uint32_t word = 0;
    cog_wait_for(&word, 0, 5);
    CHECK_EQ_UINT(0, word);
}

static volatile uint32_t signal_word;
static _Atomic int woken;

// Thread 0 changes the word and wakes everyone; the others park until it does.
static void wake_or_wait(int index) {
    if (index == 0) {
        sleep_ms(20);
        __atomic_store_n(&signal_word, 1, __ATOMIC_SEQ_CST);
        cog_wake_all(&signal_word);
    } else {
        while (__atomic_load_n(&signal_word, __ATOMIC_SEQ_CST) == 0) cog_wait(&signal_word, 0);
        woken++;
    }
}

TEST(wake_all_wakes_every_thread_parked_on_the_word) {
    signal_word = 0;
    woken = 0;
    CHECK(run_threads(4, wake_or_wait));
    CHECK_EQ_INT(3, woken);
}

#endif
