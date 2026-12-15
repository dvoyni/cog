package com.dvoyni.cog;

import android.app.NativeActivity;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.KeyEvent;
import android.view.inputmethod.BaseInputConnection;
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
 * on-screen keyboard types into, whose committed text it hands cog. Its classes.dex, beside it, is rebuilt by zig build
 * dex (architecture.md, Platform code and Input).
 */
public class CogActivity extends NativeActivity {
    /** Whether cog has text input on, which the field follows. */
    private static native boolean textInputEnabled();

    /**
     * Tells cog that the field's committed text changed from what it was last told: deleted code points went from its
     * end, then inserted, UTF-8, was appended.
     */
    private static native void textEdited(int deleted, byte[] inserted);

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

    /** The field's committed text as cog was last told it. */
    private String toldText = "";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        field = new EditText(this) {
            // An IME edits in batches, and one that only commits its composition, as finishComposingText does,
            // changes no text, so the edit is told at the end of each batch too.
            @Override
            public void onEndBatchEdit() {
                tellEdit();
            }

            @Override
            public InputConnection onCreateInputConnection(EditorInfo info) {
                InputConnection connection = super.onCreateInputConnection(info);
                return connection == null ? null : new FieldConnection(connection);
            }
        };
        // No suggestions, so a Latin keyboard commits each letter as it is typed; no extract UI, which in landscape
        // would cover the window with a field of its own.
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
        followTextInput();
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
     * Makes the field follow text input on or off, on the UI thread: cog calls it from its own, through JNI, as text
     * input turns on or off. On, the field is emptied, enabled and focused, and the keyboard shown over it; off, the
     * keyboard is hidden and the field disabled, its composition dropped untold.
     */
    public void followTextInput() {
        getMainExecutor().execute(new Runnable() {
            @Override
            public void run() {
                boolean enabled = textInputEnabled();
                if (enabled == typing) {
                    return;
                }
                InputMethodManager keyboard = getSystemService(InputMethodManager.class);
                if (enabled) {
                    toldText = "";
                    field.setText("");
                    field.setEnabled(true);
                    field.setFocusableInTouchMode(true);
                    field.requestFocus();
                    typing = true;
                    keyboard.showSoftInput(field, 0);
                } else {
                    // First, so the composition the IME commits as its connection closes is not told.
                    typing = false;
                    keyboard.hideSoftInputFromWindow(field.getWindowToken(), 0);
                    field.setFocusable(false);
                    field.setEnabled(false);
                    keyboard.restartInput(field);
                }
            }
        });
    }

    /**
     * Tells cog how the field's committed text, its text without the IME's composition, became what it is from what
     * cog was last told, if it changed: the code points after the two's common start deleted, then the rest inserted.
     */
    private void tellEdit() {
        if (!typing) {
            return;
        }
        Editable editable = field.getText();
        String text = editable.toString();
        int composingStart = BaseInputConnection.getComposingSpanStart(editable);
        int composingEnd = BaseInputConnection.getComposingSpanEnd(editable);
        if (composingStart >= 0 && composingEnd >= 0) {
            int start = Math.min(composingStart, composingEnd), end = Math.max(composingStart, composingEnd);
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
        toldText = text;
        if (deleted != 0 || inserted.length != 0) {
            textEdited(deleted, inserted);
        }
    }

    /**
     * The field's input connection, which applies the keyboard's Del itself: as a key event it would go on to
     * NativeActivity's input queue rather than to the field. It deletes the code point before the cursor, which the
     * watcher tells, and in the empty field, where it edits nothing, still deletes one character as a Backspace. With
     * a composition under way the key goes on as the IME sent it.
     */
    private final class FieldConnection extends InputConnectionWrapper {
        FieldConnection(InputConnection connection) {
            super(connection, true);
        }

        @Override
        public boolean sendKeyEvent(KeyEvent event) {
            Editable editable = field.getText();
            if (event.getKeyCode() != KeyEvent.KEYCODE_DEL || BaseInputConnection.getComposingSpanStart(editable) >= 0) {
                return super.sendKeyEvent(event);
            }
            if (typing && event.getAction() == KeyEvent.ACTION_DOWN) {
                if (editable.length() == 0) {
                    textEdited(1, NOTHING_INSERTED);
                } else {
                    deleteSurroundingTextInCodePoints(1, 0);
                }
            }
            return true;
        }
    }
}
