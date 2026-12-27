// Strings kept: one copy of each distinct string.

#include "test.h"

#include "cog.h"

#include <stdio.h>
#include <string.h>

constexpr uint32_t keeper_count = 8, string_count = 200; // the table grows a few times

static const char *kept[keeper_count][string_count];

static bool keep_item(void *, uint32_t keeper) {
    for (uint32_t i = 0; i < string_count; i++) {
        char text[32];
        snprintf(text, sizeof text, "kept string %u", i);
        kept[keeper][i] = core_api->string_keep(text);
    }
    return true;
}

TEST(equal_strings_kept_from_several_threads_are_one_pointer) {
    core_api->job_wait(core_api->job_run(keep_item, nullptr, keeper_count, COG_JOB_HIGH));
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < string_count; i++) {
        char text[32];
        snprintf(text, sizeof text, "kept string %u", i);
        if (strcmp(text, kept[0][i]) != 0) wrong++;
        for (uint32_t keeper = 1; keeper < keeper_count; keeper++)
            if (kept[keeper][i] != kept[0][i]) wrong++;
    }
    CHECK_EQ_UINT(0, wrong);
    CHECK(!core_api->string_keep(nullptr));
    CHECK_EQ_STR("", core_api->string_keep(""));
}
