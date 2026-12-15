package com.dvoyni.cog;

import android.app.NativeActivity;
import android.graphics.Insets;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowInsets;

/**
 * cog's activity, which a game's manifest names: the framework's NativeActivity, which loads the game's library and
 * calls cog's ANativeActivity_onCreate. At its first onCreate in the process cog finds this class through the
 * activity's class loader and registers its natives, and it calls the activity alive through JNI from any thread, so a
 * method cog calls posts what it does to the UI thread rather than waiting for it. Its classes.dex, beside it, is
 * rebuilt by zig build dex (architecture.md, Platform code).
 */
public class CogActivity extends NativeActivity {
    /**
     * Tells cog what covers the window's edges, in pixels: the display cutout's left, top, right and bottom insets,
     * then the visible system bars', then the size of the window they are for, its metrics, 0 by 0 where Android does
     * not tell it, as at API 29, then the decor view's size laid out with them, 0 by 0 until its layout.
     */
    private static native void insetsChanged(int cutoutLeft, int cutoutTop, int cutoutRight, int cutoutBottom,
            int barsLeft, int barsTop, int barsRight, int barsBottom, int windowWidth, int windowHeight,
            int laidOutWidth, int laidOutHeight);

    /** The insets Android applied to the window last, null before the first, and the window's metrics then. */
    private WindowInsets appliedInsets;
    private int windowWidth, windowHeight;

    /**
     * Sets the insets listener on the decor view, which tells cog the insets each time Android applies them to the
     * window, with the window's metrics as its size, since the view, laid out after its insets, still has its size from
     * before a turn. Those metrics are the window's bounds, which a window kept off the cutout or the bars, as where it
     * is not edge to edge, is smaller than: so the insets are told again with the view's size too, each time its
     * layout changes that size.
     */
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            appliedInsets = insets;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                Rect window = getWindowManager().getCurrentWindowMetrics().getBounds();
                windowWidth = window.width();
                windowHeight = window.height();
            }
            tellInsets(insets, 0, 0);
            return view.onApplyWindowInsets(insets);
        });
        decor.addOnLayoutChangeListener((view, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
            boolean resized = right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && appliedInsets != null && resized) {
                tellInsets(appliedInsets, right - left, bottom - top);
            }
        });
    }

    /**
     * Tells cog the display cutout's and the visible system bars' insets, without the gesture zones or the keyboard,
     * with the window's metrics and the view's size laid out. API 29 lacks both: it gives the cutout's safe insets, the
     * system window insets with the keyboard left out of the bottom one by the stable inset, the navigation bar's, and
     * no sizes.
     */
    @SuppressWarnings("deprecation")
    private void tellInsets(WindowInsets insets, int laidOutWidth, int laidOutHeight) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Insets cutout = insets.getInsets(WindowInsets.Type.displayCutout());
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            insetsChanged(cutout.left, cutout.top, cutout.right, cutout.bottom, bars.left, bars.top, bars.right,
                    bars.bottom, windowWidth, windowHeight, laidOutWidth, laidOutHeight);
            return;
        }
        DisplayCutout cutout = insets.getDisplayCutout();
        insetsChanged(cutout != null ? cutout.getSafeInsetLeft() : 0, cutout != null ? cutout.getSafeInsetTop() : 0,
                cutout != null ? cutout.getSafeInsetRight() : 0, cutout != null ? cutout.getSafeInsetBottom() : 0,
                insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                insets.getSystemWindowInsetRight(),
                Math.min(insets.getSystemWindowInsetBottom(), insets.getStableInsetBottom()), 0, 0, 0, 0);
    }
}
