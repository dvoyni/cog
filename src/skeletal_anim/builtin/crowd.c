// A crowd posed (architecture.md, Skeletal animation, When a pose is made): its characters split over the workers, and
// how many were posed and how long it took, for the profiler (architecture.md, cog's metrics).

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "cog.h"
#include "core/api.h"

// ---- over threads

// So many the calling thread does alone. On a 16-core desktop waking the workers takes some 50 us, and a character that
// plays 1.4 with 50 joints and 0.5 with 15, so a split pays from about 40 of the first and 130 of the second.
constexpr uint32_t most_unsplit = 64;
constexpr uint32_t characters_an_item = 16;

typedef struct split {
    void (*work_out)(void *payload, uint32_t first, uint32_t end);
    void *payload;
    uint32_t count;
} split;

static bool run_item(void *payload, uint32_t index) {
    const split *crowd = payload;
    const uint32_t first = index * characters_an_item, left = crowd->count - first;
    crowd->work_out(crowd->payload, first, left > characters_an_item ? first + characters_an_item : crowd->count);
    return true;
}

void skeletal_anim_split_characters(uint32_t count, void (*work_out)(void *payload, uint32_t first, uint32_t end),
                                    void *payload) {
    if (count <= most_unsplit) {
        work_out(payload, 0, count);
        return;
    }
    split crowd = {work_out, payload, count};
    const cog_job job = core_api->job_run(run_item, &crowd, (count - 1) / characters_an_item + 1, COG_JOB_HIGH);
    core_api->job_wait(job);
    core_api->job_release(job);
}

// ---- metrics

static cog_kept_metric characters_posed = {"cog.skeletal_anim.characters", COG_METRIC_COUNT, false};
static cog_kept_metric joints_posed = {"cog.skeletal_anim.joints", COG_METRIC_COUNT, false};
static cog_kept_metric pose_time = {"cog.skeletal_anim.pose", COG_METRIC_SECONDS, false};

void skeletal_anim_count_posed(uint32_t joint_count) {
    metric_count(&characters_posed, 1);
    metric_count(&joints_posed, joint_count);
}

double skeletal_anim_begin_posing(void) {
    return metric_begin_timing(&pose_time);
}

void skeletal_anim_end_posing(double began) {
    metric_end_timing(&pose_time, began);
}
