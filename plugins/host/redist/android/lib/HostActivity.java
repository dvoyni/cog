package com.dvoyni.cog;

import android.app.NativeActivity;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
import android.os.Build;
import android.os.Bundle;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowInsets;

/**
 * The activity of a cog game's APK, which cogship's manifest names: the
 * framework's NativeActivity, which runs the game's library, telling host
 * what covers its window and which way its display is rotated, and taking
 * host's requested orientations. host's entry point registers its natives. Its
 * compiled classes.dex, beside it, is rebuilt by go generate in host's
 * folder; see ../../../docs/design.md, "Android: the Java class".
 */
public class HostActivity extends NativeActivity {
    /**
     * Tells host what covers the window's edges, in pixels: the display
     * cutout's left, top, right and bottom insets, then the visible system
     * bars', then the on-screen keyboard's, then the width and the height of
     * the window they are for, zero where Android does not tell it.
     */
    private static native void insetsChanged(int[] insets);

    /**
     * Tells host that Android asked the app to trim its memory, at level,
     * one of ComponentCallbacks2's TRIM_MEMORY_ levels.
     */
    private static native void trimMemory(int level);

    /**
     * Tells host the display's rotation, one of Surface's ROTATION_ values,
     * and whether the display is wider than tall at ROTATION_0, its natural
     * orientation.
     */
    private static native void rotationChanged(int rotation, boolean naturalLandscape);

    /** The rotation last told to rotationChanged, -1 before the first. */
    private int reportedRotation = -1;

    /**
     * Tells host the display's rotation as the display changes, for a half
     * turn, which changes no configuration, that changes no inset either.
     */
    private final DisplayManager.DisplayListener rotationListener = new DisplayManager.DisplayListener() {
        @Override
        public void onDisplayAdded(int displayId) {
        }

        @Override
        public void onDisplayRemoved(int displayId) {
        }

        @Override
        public void onDisplayChanged(int displayId) {
            reportRotation();
        }
    };

    /**
     * Sets the insets listener, which tells host the display's rotation
     * before what covers the window, as a turn changes both, and tells host
     * the display's rotation, now and as the display changes.
     */
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().getDecorView().setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
            @Override
            public WindowInsets onApplyWindowInsets(View view, WindowInsets insets) {
                reportRotation();
                insetsChanged(readInsets(insets));
                return view.onApplyWindowInsets(insets);
            }
        });
        reportRotation();
        ((DisplayManager) getSystemService(DISPLAY_SERVICE)).registerDisplayListener(rotationListener, null);
    }

    /** Stops telling host the display's rotation as the display changes. */
    @Override
    protected void onDestroy() {
        ((DisplayManager) getSystemService(DISPLAY_SERVICE)).unregisterDisplayListener(rotationListener);
        super.onDestroy();
    }

    /**
     * Tells host the display's rotation, as a quarter turn changes the
     * configuration, before NativeActivity reads the window's sizes again.
     */
    @Override
    public void onConfigurationChanged(Configuration configuration) {
        reportRotation();
        super.onConfigurationChanged(configuration);
    }

    /**
     * Asks Android to turn the activity only to screenOrientation, one of
     * ActivityInfo's SCREEN_ORIENTATION_ values, on Java's main thread: host
     * calls it from the kernel's.
     */
    public void requestOrientations(final int screenOrientation) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                setRequestedOrientation(screenOrientation);
            }
        });
    }

    /**
     * Hands host the level of every trim of memory Android asks, which
     * NativeActivity does not forward.
     */
    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        trimMemory(level);
    }

    /**
     * Tells rotationChanged the display's rotation where it differs from the
     * one last told. Its mode's physical size is the display's at
     * ROTATION_0, whichever way it is turned.
     */
    @SuppressWarnings("deprecation")
    private void reportRotation() {
        Display display = getWindowManager().getDefaultDisplay();
        int rotation = display.getRotation();
        if (rotation == reportedRotation) {
            return;
        }
        reportedRotation = rotation;
        Display.Mode mode = display.getMode();
        rotationChanged(rotation, mode.getPhysicalWidth() > mode.getPhysicalHeight());
    }

    /**
     * Answers the display cutout's, the visible system bars' and the
     * keyboard's insets, four each, and the window's size, as insetsChanged
     * takes them, without the gesture zones or a hidden bar. The size is the
     * window's metrics, since the view, laid out after its insets, still has
     * its size from before a turn. API 29, which tells the bars and the
     * keyboard together and has no metrics, gives the cutout's safe insets,
     * the keyboard as what reaches above the stable bottom inset, the
     * navigation bar's, and no size.
     */
    @SuppressWarnings("deprecation")
    private int[] readInsets(WindowInsets insets) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Insets cutout = insets.getInsets(WindowInsets.Type.displayCutout());
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            Insets keyboard = insets.getInsets(WindowInsets.Type.ime());
            Rect bounds = getWindowManager().getCurrentWindowMetrics().getBounds();
            return new int[] {
                cutout.left, cutout.top, cutout.right, cutout.bottom,
                bars.left, bars.top, bars.right, bars.bottom,
                keyboard.left, keyboard.top, keyboard.right, keyboard.bottom,
                bounds.width(), bounds.height(),
            };
        }
        int[] values = new int[14];
        DisplayCutout cutout = insets.getDisplayCutout();
        if (cutout != null) {
            values[0] = cutout.getSafeInsetLeft();
            values[1] = cutout.getSafeInsetTop();
            values[2] = cutout.getSafeInsetRight();
            values[3] = cutout.getSafeInsetBottom();
        }
        int systemBottom = insets.getSystemWindowInsetBottom();
        int barsBottom = Math.min(systemBottom, insets.getStableInsetBottom());
        values[4] = insets.getSystemWindowInsetLeft();
        values[5] = insets.getSystemWindowInsetTop();
        values[6] = insets.getSystemWindowInsetRight();
        values[7] = barsBottom;
        if (systemBottom > barsBottom) {
            values[11] = systemBottom;
        }
        return values;
    }
}
