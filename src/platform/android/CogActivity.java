package com.dvoyni.cog;

import android.app.NativeActivity;

/**
 * cog's activity, which a game's manifest names: the framework's NativeActivity, which loads the game's library and
 * calls cog's ANativeActivity_onCreate. At its first onCreate in the process cog finds this class through the
 * activity's class loader and registers its natives, and it calls the activity alive through JNI from any thread, so a
 * method cog calls posts what it does to the UI thread rather than waiting for it. Its classes.dex, beside it, is
 * rebuilt by zig build dex (architecture.md, Platform code).
 */
public class CogActivity extends NativeActivity {
    /**
     * Tells cog that Android asked the app to trim its memory, at level, one of ComponentCallbacks2's TRIM_MEMORY_
     * levels.
     */
    private static native void trimMemory(int level);

    /**
     * Hands cog every trim of memory Android asks, which NativeActivity does not forward: from API 34 it is the only
     * low-memory warning, since onLowMemory is never called.
     */
    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        trimMemory(level);
    }
}
