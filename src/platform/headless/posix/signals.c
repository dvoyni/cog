// The signals that ask a headless game to close: Ctrl+C's SIGINT, and SIGTERM, which a service's stop sends, on Linux
// and macOS (architecture.md, Headless platform; headless.h).

// sigaction, which glibc declares under -std=c23 only when asked, before the first header.
#define _DEFAULT_SOURCE

#include "platform/headless/headless.h"

#if defined(__ANDROID__) || TARGET_OS_IOS

void cog_platform_headless_start_hearing_close(void) {}

void cog_platform_headless_stop_hearing_close(void) {}

#else

#include <signal.h>

static const int signals[] = {SIGINT, SIGTERM};
constexpr int signal_count = sizeof signals / sizeof *signals;
static struct sigaction replaced_actions[signal_count];

static void handle_signal(int) {
    cog_platform_headless_ask_to_close();
}

void cog_platform_headless_start_hearing_close(void) {
    // Restarted, so that a file's read or write the signal lands on does not fail.
    struct sigaction action = {.sa_handler = handle_signal, .sa_flags = SA_RESTART};
    sigemptyset(&action.sa_mask);
    for (int i = 0; i < signal_count; i++) sigaction(signals[i], &action, &replaced_actions[i]);
}

void cog_platform_headless_stop_hearing_close(void) {
    for (int i = 0; i < signal_count; i++) sigaction(signals[i], &replaced_actions[i], nullptr);
}

#endif
