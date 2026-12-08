package com.dvoyni.cog;

import android.app.NativeActivity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.nio.charset.StandardCharsets;

/**
 * The activity of a cog game's APK, which cogship's manifest names: the
 * framework's NativeActivity, which runs the game's library, telling host
 * what covers its window and which way its display is rotated, holding the
 * hidden text field the on-screen keyboard types into, opening URLs for it
 * and taking host's requested orientations. host's entry point registers
 * its natives. Its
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
     * Tells host that the on-screen keyboard edited the hidden field: it
     * deleted that many characters, code points, from the end of what host
     * was last told, then appended inserted, UTF-8.
     */
    private static native void textEdited(int deleted, byte[] inserted);

    /** Nothing appended, for an edit that only deletes. */
    private static final byte[] NOTHING_INSERTED = new byte[0];

    /**
     * The hidden field the on-screen keyboard types into: it never draws,
     * as the game draws the whole window, and is enabled and focusable only
     * while the keyboard is shown, so a physical key brings no keyboard back
     * to type into it.
     */
    private EditText field;

    /** What host was last told the field holds. */
    private String toldText = "";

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
        field = new EditText(this);
        // No suggestions, so the keyboard retypes less; no extract UI, which
        // in landscape would cover the window with a field of its own.
        field.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        field.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI
                | EditorInfo.IME_FLAG_NO_FULLSCREEN);
        field.setEnabled(false);
        field.setFocusable(false);
        field.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {}

            @Override
            public void onTextChanged(CharSequence text, int start, int before, int count) {}

            @Override
            public void afterTextChanged(Editable editable) {
                tellEdit(editable.toString());
            }
        });
        // Del in the empty field deletes what the game's own field held
        // before the keyboard was shown: one character, as a Backspace.
        field.setOnKeyListener(new View.OnKeyListener() {
            @Override
            public boolean onKey(View view, int keyCode, KeyEvent event) {
                if (keyCode != KeyEvent.KEYCODE_DEL || field.length() != 0) {
                    return false;
                }
                if (event.getAction() == KeyEvent.ACTION_DOWN) {
                    textEdited(1, NOTHING_INSERTED);
                }
                return true;
            }
        });
        // The keyboard's action key edits nothing, and leaves the keyboard
        // shown, which the field's default action would hide.
        field.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView view, int actionId, KeyEvent event) {
                return true;
            }
        });
        addContentView(field, new FrameLayout.LayoutParams(1, 1));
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
     * Opens url with the app that takes it, such as the browser for https://,
     * through Intent.ACTION_VIEW, and answers false when no app takes it.
     * host calls it from any thread.
     */
    public boolean openURL(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
            return true;
        } catch (ActivityNotFoundException e) {
            return false;
        }
    }

    /**
     * Empties, enables and focuses the hidden field and shows the on-screen
     * keyboard over it, on the activity's main thread. Any thread may call
     * it: host calls it through JNI.
     */
    public void showKeyboard() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                toldText = "";
                field.setText("");
                field.setEnabled(true);
                field.setFocusableInTouchMode(true);
                field.requestFocus();
                getSystemService(InputMethodManager.class).showSoftInput(field, 0);
            }
        });
    }

    /**
     * Hides the on-screen keyboard and disables the hidden field, on the
     * activity's main thread. Any thread may call it: host calls it through
     * JNI.
     */
    public void hideKeyboard() {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                InputMethodManager keyboard = getSystemService(InputMethodManager.class);
                keyboard.hideSoftInputFromWindow(field.getWindowToken(), 0);
                field.setFocusable(false);
                field.setEnabled(false);
                keyboard.restartInput(field);
            }
        });
    }

    /**
     * Tells host how the field's text became text from what it was last
     * told, if it changed: the code points after the two's common start
     * deleted, then the rest of text inserted, so host copies bytes and
     * builds no string.
     */
    private void tellEdit(String text) {
        int common = 0;
        int shorter = Math.min(toldText.length(), text.length());
        while (common < shorter && toldText.charAt(common) == text.charAt(common)) {
            common++;
        }
        // A surrogate pair differing in its second half differs whole.
        if (common > 0 && Character.isHighSurrogate(toldText.charAt(common - 1))) {
            common--;
        }
        int deleted = toldText.codePointCount(common, toldText.length());
        byte[] inserted = text.substring(common).getBytes(StandardCharsets.UTF_8);
        toldText = text;
        if (deleted != 0 || inserted.length != 0) {
            textEdited(deleted, inserted);
        }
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
