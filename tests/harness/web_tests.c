// The harness's page on the web: a script's DOM event reaches the page untrusted and gives it no user activation,
// while the runner's trusted click and key give it activation (test.h). Each runs in a child, a page of its own, whose
// activation starts unset.

#include "cog.h"
#include "test.h"

#if defined(__wasm__)

TEST_CHILD(web_dispatches_a_key_event) {
    cog_plugin_register_builtins();
    test_get_apis();
    CHECK_EQ_INT(1, test_web_run_script("let heard = 0;"
                                        "document.addEventListener('keydown', (event) => {"
                                        "  if (event.code === 'KeyA' && !event.isTrusted) heard++;"
                                        "});"
                                        "document.dispatchEvent(new KeyboardEvent('keydown', { code: 'KeyA' }));"
                                        "return heard;"));
    CHECK(!test_web_run_script("return navigator.userActivation.hasBeenActive;"));
}

TEST(a_dispatched_dom_event_reaches_the_page_untrusted_without_user_activation) {
    struct test_child child;
    SPAWN(web_dispatches_a_key_event, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

TEST_CHILD(web_takes_trusted_input) {
    cog_plugin_register_builtins();
    test_get_apis();
    test_web_run_script("window.trustedClicks = 0; window.trustedKeys = 0;"
                        "document.addEventListener('click', (event) => { if (event.isTrusted) trustedClicks++; });"
                        "document.addEventListener('keydown', (event) => {"
                        "  if (event.isTrusted && event.code === 'KeyA') trustedKeys++;"
                        "});");
    CHECK(!test_web_run_script("return navigator.userActivation.hasBeenActive;"));
    test_web_trusted_click(10, 10);
    CHECK_EQ_INT(1, test_web_run_script("return trustedClicks;"));
    CHECK(test_web_run_script("return navigator.userActivation.hasBeenActive;"));
    test_web_trusted_key_press("KeyA");
    CHECK_EQ_INT(1, test_web_run_script("return trustedKeys;"));
}

TEST(the_runners_trusted_click_and_key_reach_the_page_and_give_it_user_activation) {
    struct test_child child;
    SPAWN(web_takes_trusted_input, &child);
    CHECK_EQ_STR("", child.output);
    CHECK_EQ_INT(0, child.exit_code);
}

#endif
