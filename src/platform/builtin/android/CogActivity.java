package com.dvoyni.cog;

import android.app.NativeActivity;
import android.graphics.Insets;
import android.graphics.Matrix;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.text.Editable;
import android.text.Selection;
import android.text.TextWatcher;
import android.view.DisplayCutout;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.CursorAnchorInfo;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.TextView;
import java.nio.charset.StandardCharsets;

/**
 * cog's activity, which a game's manifest names: the framework's NativeActivity, which loads the game's library and
 * calls cog's ANativeActivity_onCreate. At its first onCreate in the process cog finds this class through the
 * activity's class loader and registers its natives, and it calls the activity alive through JNI from any thread, so a
 * method cog calls posts what it does to the UI thread rather than waiting for it. It holds the hidden field the
 * on-screen keyboard types into, whose committed text and composition it hands cog, tells cog what covers the window's
 * edges, and hands it each trim of memory. Its classes.dex, beside it, is rebuilt by zig build dex (architecture.md,
 * Platform code, Input and Window).
 */
public class CogActivity extends NativeActivity {
    /** The InputType of the kind cog has text input on with, which the field follows; 0 while it is off. */
    private static native int textInputType();

    /**
     * The candidate area's caret cog was last given, in window pixels: its x, and its line's top and bottom.
     */
    private static native float[] textInputCaret();

    /**
     * Tells cog that the field's committed text changed from what it was last told: deleted code points went from its
     * end, then inserted, UTF-8, was appended; and that the IME's composition is now composition, UTF-8, "" for none,
     * its selection from selectionStart to selectionEnd in UTF-16 units from its start.
     */
    private static native void textEdited(int deleted, byte[] inserted, byte[] composition, int selectionStart,
            int selectionEnd);

    /** Tells cog that the keyboard's action key was pressed. */
    private static native void actionKeyPressed();

    /** Nothing appended, for an edit that only deletes. */
    private static final byte[] NOTHING_INSERTED = new byte[0];

    /**
     * The hidden field the on-screen keyboard types into, 1 by 1 pixel: it never draws, as NativeActivity takes the
     * window's surface. It is enabled and focusable only while text input is on, so a hardware key cannot bring a
     * keyboard back to type into it.
     */
    private EditText field;

    /** Whether the field follows text input on: enabled, focused and the keyboard shown over it. */
    private boolean typing;

    /** The input type the field was given last, while typing. */
    private int typingType;

    /** The field's committed text as cog was last told it. */
    private String toldText = "";

    /** The composition and its selection as cog was last told them. */
    private String toldComposition = "";
    private int toldSelectionStart, toldSelectionEnd;

    /** The field's input connection the IME was given last, null before the first. */
    private InputConnection connection;

    /** Whether the IME asked for the caret at each change of it, through requestCursorUpdates. */
    private boolean monitoringCaret;

    /**
     * Tells cog what covers the window's edges, in pixels: the display cutout's left, top, right and bottom insets,
     * then the visible system bars', then the on-screen keyboard's bottom one, then the size of the window they are
     * for, its metrics, 0 by 0 where Android does not tell it, as at API 29, then the decor view's size laid out with
     * them, 0 by 0 until its layout.
     */
    private static native void insetsChanged(int cutoutLeft, int cutoutTop, int cutoutRight, int cutoutBottom,
            int barsLeft, int barsTop, int barsRight, int barsBottom, int keyboardBottom, int windowWidth,
            int windowHeight, int laidOutWidth, int laidOutHeight);

    /** The insets Android applied to the window last, null before the first, and the window's metrics then. */
    private WindowInsets appliedInsets;
    private int windowWidth, windowHeight;
    /** Whether insets were applied since the decor view's last layout. */
    private boolean insetsAppliedSinceLayout;

    /**
     * Sets the insets listener on the decor view, which tells cog the insets each time Android applies them to the
     * window, with the window's metrics as its size, since the view, laid out after its insets, still has its size from
     * before a turn. Those metrics are the window's bounds, which a window kept off the cutout or the bars, as where it
     * is not edge to edge, is smaller than: so the insets are told again with the view's size too, at each layout that
     * follows new insets, as where fullscreen hides the bars and the size stays, or changes that size. Then makes the
     * hidden text field, and has it follow text input as it stands.
     */
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        View decor = getWindow().getDecorView();
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            appliedInsets = insets;
            insetsAppliedSinceLayout = true;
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
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R && appliedInsets != null
                    && (resized || insetsAppliedSinceLayout)) {
                tellInsets(appliedInsets, right - left, bottom - top);
            }
            insetsAppliedSinceLayout = false;
        });
        field = new EditText(this) {
            // An IME edits in batches, and one that only commits its composition, as finishComposingText does,
            // changes no text, so the edit is told at the end of each batch too.
            @Override
            public void onEndBatchEdit() {
                tellEdit();
            }

            @Override
            public InputConnection onCreateInputConnection(EditorInfo info) {
                InputConnection made = super.onCreateInputConnection(info);
                monitoringCaret = false;
                connection = made == null ? null : new FieldConnection(made);
                return connection;
            }
        };
        // No extract UI, which in landscape would cover the window with a field of its own. The input type is the
        // kind's, which cog gives as text input turns on.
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
                tellEdit();
            }
        });
        // The action key edits nothing, and leaves the keyboard shown, which the field's default action would hide. A
        // key event, as a hardware Enter's, comes going down and then up: it is told once.
        field.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView view, int actionId, KeyEvent event) {
                if (typing && (event == null || event.getAction() == KeyEvent.ACTION_DOWN)) {
                    actionKeyPressed();
                }
                return true;
            }
        });
        addContentView(field, new FrameLayout.LayoutParams(1, 1));
        // An activity Android makes again follows text input as it stands.
        followTextInput(false);
    }

    /**
     * Shows the keyboard again as the window regains focus while text input is on: showing it fails while the window
     * has none, as when an activity Android makes again follows text input before its window shows.
     */
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && typing) {
            getSystemService(InputMethodManager.class).showSoftInput(field, 0);
        }
    }

    /**
     * Makes the field follow text input on, off or to another kind, and its candidate area, on the UI thread: cog calls
     * it from its own, through JNI, as either changes. On, the field is emptied, given the kind's input type, enabled
     * and focused, and the keyboard shown over it; another kind while on gives the field its input type and restarts
     * the keyboard's input, since the input connection reads the type as it is made; off, the composition is committed
     * and told, then the keyboard is hidden and the field disabled. asked says that the game set text input, not its
     * candidate area alone: on already, the keyboard is shown again, which the player may have closed, and one still
     * shown stays as it is. An IME monitoring the caret is sent it.
     */
    public void followTextInput(final boolean asked) {
        getMainExecutor().execute(new Runnable() {
            @Override
            public void run() {
                followKind(asked);
                if (typing && monitoringCaret) {
                    sendCaret();
                }
            }
        });
    }

    /** Has the field follow text input's kind, on the UI thread, the keyboard shown again where it was asked. */
    private void followKind(boolean asked) {
        int type = textInputType();
        boolean enabled = type != 0;
        InputMethodManager keyboard = getSystemService(InputMethodManager.class);
        if (enabled && typing) {
            if (type != typingType) {
                typingType = type;
                field.setInputType(type);
                keyboard.restartInput(field);
            }
            if (asked) {
                keyboard.showSoftInput(field, 0);
            }
            return;
        }
        if (enabled) {
            toldText = "";
            toldComposition = "";
            toldSelectionStart = toldSelectionEnd = 0;
            field.setText("");
            typingType = type;
            field.setInputType(type);
            field.setEnabled(true);
            field.setFocusableInTouchMode(true);
            field.requestFocus();
            typing = true;
            keyboard.showSoftInput(field, 0);
        } else if (typing) {
            if (connection != null) {
                connection.finishComposingText();
            }
            tellEdit();
            // Then, so nothing the IME does as its connection closes is told.
            typing = false;
            keyboard.hideSoftInputFromWindow(field.getWindowToken(), 0);
            field.setFocusable(false);
            field.setEnabled(false);
            keyboard.restartInput(field);
        }
    }

    /**
     * Sends the IME the candidate area's caret as the field's CursorAnchorInfo, in window pixels, which the matrix
     * places on the screen: so the IME places its candidates there, and nothing reads the 1 by 1 field's own caret.
     */
    private void sendCaret() {
        float[] caret = textInputCaret();
        int[] origin = new int[2];
        getWindow().getDecorView().getLocationOnScreen(origin);
        Matrix matrix = new Matrix();
        matrix.setTranslate(origin[0], origin[1]);
        CursorAnchorInfo info = new CursorAnchorInfo.Builder()
                .setMatrix(matrix)
                .setInsertionMarkerLocation(caret[0], caret[1], caret[2], caret[2],
                        CursorAnchorInfo.FLAG_HAS_VISIBLE_REGION)
                .build();
        getSystemService(InputMethodManager.class).updateCursorAnchorInfo(field, info);
    }

    /**
     * Tells cog how the field's committed text, its text without the IME's composing span, became what it is from what
     * cog was last told, and the composing span's text with the field's selection inside it, if either changed: the code
     * points after the two texts' common start deleted, then the rest inserted.
     */
    private void tellEdit() {
        if (!typing) {
            return;
        }
        Editable editable = field.getText();
        String text = editable.toString();
        String composition = "";
        int selectionStart = 0, selectionEnd = 0;
        int composingStart = BaseInputConnection.getComposingSpanStart(editable);
        int composingEnd = BaseInputConnection.getComposingSpanEnd(editable);
        if (composingStart >= 0 && composingEnd >= 0) {
            int start = Math.min(composingStart, composingEnd), end = Math.max(composingStart, composingEnd);
            composition = text.substring(start, end);
            int anchor = Selection.getSelectionStart(editable), cursor = Selection.getSelectionEnd(editable);
            selectionStart = Math.max(0, Math.min(Math.min(anchor, cursor) - start, end - start));
            selectionEnd = Math.max(0, Math.min(Math.max(anchor, cursor) - start, end - start));
            text = text.substring(0, start) + text.substring(end);
        }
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
        boolean composed = !composition.equals(toldComposition) || selectionStart != toldSelectionStart
                || selectionEnd != toldSelectionEnd;
        toldText = text;
        toldComposition = composition;
        toldSelectionStart = selectionStart;
        toldSelectionEnd = selectionEnd;
        if (deleted != 0 || inserted.length != 0 || composed) {
            textEdited(deleted, inserted, composition.getBytes(StandardCharsets.UTF_8), selectionStart, selectionEnd);
        }
    }

    /**
     * Tells cog the display cutout's and the visible system bars' insets, without the gesture zones or the keyboard,
     * then the keyboard's own at the bottom, with the window's metrics and the view's size laid out. API 29 lacks
     * them: it gives the cutout's safe insets, the system window insets with the keyboard left out of the bottom one by
     * the stable inset, the navigation bar's, the keyboard's as the bottom system window inset less the stable one, and
     * no sizes.
     */
    @SuppressWarnings("deprecation")
    private void tellInsets(WindowInsets insets, int laidOutWidth, int laidOutHeight) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            Insets cutout = insets.getInsets(WindowInsets.Type.displayCutout());
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            Insets keyboard = insets.getInsets(WindowInsets.Type.ime());
            insetsChanged(cutout.left, cutout.top, cutout.right, cutout.bottom, bars.left, bars.top, bars.right,
                    bars.bottom, keyboard.bottom, windowWidth, windowHeight, laidOutWidth, laidOutHeight);
            return;
        }
        DisplayCutout cutout = insets.getDisplayCutout();
        insetsChanged(cutout != null ? cutout.getSafeInsetLeft() : 0, cutout != null ? cutout.getSafeInsetTop() : 0,
                cutout != null ? cutout.getSafeInsetRight() : 0, cutout != null ? cutout.getSafeInsetBottom() : 0,
                insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                insets.getSystemWindowInsetRight(),
                Math.min(insets.getSystemWindowInsetBottom(), insets.getStableInsetBottom()),
                Math.max(insets.getSystemWindowInsetBottom() - insets.getStableInsetBottom(), 0), 0, 0, 0, 0);
    }
    /**
     * The field's input connection, which applies the keyboard's Del itself: as a key event it would go on to
     * NativeActivity's input queue rather than to the field. It deletes the code point before the cursor, which the
     * watcher tells. With a composition under way the key goes on as the IME sent it. A delete before the cursor in
     * the empty field, where it edits nothing, is still told as one Backspace, whether it comes as the key or as the
     * delete AOSP's keyboard sends for its Del there. An IME asking for the caret by requestCursorUpdates is sent the
     * candidate area's, never the field's, which the system would scroll the window to show.
     */
    private final class FieldConnection extends InputConnectionWrapper {
        FieldConnection(InputConnection connection) {
            super(connection, true);
        }

        @Override
        public boolean sendKeyEvent(KeyEvent event) {
            if (event.getKeyCode() != KeyEvent.KEYCODE_DEL
                    || BaseInputConnection.getComposingSpanStart(field.getText()) >= 0) {
                return super.sendKeyEvent(event);
            }
            if (typing && event.getAction() == KeyEvent.ACTION_DOWN) {
                deleteSurroundingTextInCodePoints(1, 0);
            }
            return true;
        }

        @Override
        public boolean deleteSurroundingText(int beforeLength, int afterLength) {
            tellDeleteInEmptyField(beforeLength);
            return super.deleteSurroundingText(beforeLength, afterLength);
        }

        @Override
        public boolean deleteSurroundingTextInCodePoints(int beforeLength, int afterLength) {
            tellDeleteInEmptyField(beforeLength);
            return super.deleteSurroundingTextInCodePoints(beforeLength, afterLength);
        }

        /** Tells a delete before the cursor in the empty field, which edits nothing, as one Backspace. */
        private void tellDeleteInEmptyField(int beforeLength) {
            if (typing && beforeLength > 0 && field.getText().length() == 0) {
                textEdited(1, NOTHING_INSERTED, NOTHING_INSERTED, 0, 0);
            }
        }

        /**
         * Sends the caret at once where the IME asks it, and at each change of the candidate area while it monitors
         * it, as followTextInput hears of it.
         */
        @Override
        public boolean requestCursorUpdates(int cursorUpdateMode) {
            monitoringCaret = (cursorUpdateMode & InputConnection.CURSOR_UPDATE_MONITOR) != 0;
            if (typing && (cursorUpdateMode & InputConnection.CURSOR_UPDATE_IMMEDIATE) != 0) {
                sendCaret();
            }
            return true;
        }

        /** From API 33, with a filter of what to send, of which the caret is all there is. */
        @Override
        public boolean requestCursorUpdates(int cursorUpdateMode, int cursorUpdateFilter) {
            return requestCursorUpdates(cursorUpdateMode);
        }
    }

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
