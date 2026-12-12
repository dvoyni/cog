// platform's functions this system still stubs where another implements them: each does nothing and returns its
// zero value until its ticket implements it here, moving it out of this file.
// The web's disk file systems come with #1627, and its cog_test_run with #1614.

#include "core/core.h"
#include "cog_test.h"

cog_fs cog_fs_create_disk(const char *) { return (cog_fs){}; }
cog_fs_rw cog_fs_rw_create_disk(const char *, const char *) { return (cog_fs_rw){}; }
int cog_test_run(const cog_test_desc *, cog_test_fn, void *) { return 0; }
