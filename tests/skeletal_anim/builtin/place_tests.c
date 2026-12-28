// Places for new motions among the 8 (architecture.md, Skeletal animation, What plays), read through skeletal_anim's
// private header: how many, whose, and none of what is to stay.

#include "skeletal_anim/builtin/skeletal_anim.h"
#include "skeletal_anim/characters.h"
#include "test.h"

#include "cog.h"
#include "cog/test.h"

static void check_places(void) {
    const cog_skeleton skeleton = create_skeleton(&(cog_joint){"hips", nullptr, {{}, unturned, unscaled}}, 1);
    const cog_motion motion =
        skeletal_anim_api->motion_create(core_api->new_resource_id(), &(cog_motion_desc){.skeleton = skeleton});
    cog_motion_state all;
    for (int i = 0; i < COG_MOTION_MAX_PLAYING; i++)
        all.motions[i] = (cog_motion_playing){.motion = motion, .speed = 1};
    all.spawned = 0;
    cog_motion_playing *places[COG_MOTION_MAX_PLAYING];
    cog_motion_state state = all;
    CHECK(!skeletal_anim_find_places(&state, 5, 1, places));
    // One over, one free and two on their way out, the later the lighter. They come in their own order, as a mix's
    // motions stand.
    all.motions[1].motion.id = 0;
    all.motions[2].leaving = 1, all.motions[2].fade_start = 4, all.motions[2].fade_length = 1.25f;
    all.motions[4].leaving = 1, all.motions[4].fade_start = 3, all.motions[4].fade_length = 8;
    all.motions[7].leaving = 1, all.motions[7].fade_start = 1, all.motions[7].fade_length = 2;
    state = all;
    CHECK(skeletal_anim_find_places(&state, 5, 3, places));
    CHECK(places[0] == &state.motions[1] && places[1] == &state.motions[4] && places[2] == &state.motions[7]);
    state = all;
    CHECK(skeletal_anim_find_places(&state, 5, 4, places));
    CHECK(places[1] == &state.motions[2]);
    state = all;
    CHECK(!skeletal_anim_find_places(&state, 5, 5, places));
}

TEST_CHILD(finds_places) {
    compose();
    run_stepping(0.25f, check_places);
}

TEST(new_motions_take_free_places_then_those_of_the_oldest_on_their_way_out_and_never_ones_that_are_to_stay) {
    CHECK_CHILD_PASSED(finds_places);
}
