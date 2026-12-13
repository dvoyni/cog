// platform's functions the native systems but macOS, Windows and Linux still stub where those implement them: each
// does nothing and returns its zero value until its system's ticket implements it, moving it out of this file. iOS's
// cog_test_run comes with #1639 and Android's with #1651.

#include "core/core.h"
#include "cog_test.h"

int cog_test_run(const cog_test_desc *, cog_test_fn, void *) { return 0; }
