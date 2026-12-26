// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.database.ContentObserver;
import android.graphics.Insets;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.InputType;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.EnumMap;

import dev.rtx.wifiregion.CaptivePortalState.Mode;

import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;

public final class CaptivePortalActivity extends Activity {
    private final EnumMap<Mode, RadioButton> choices = new EnumMap<>(Mode.class);
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable reload = this::refresh;
    private boolean visible;
    private CaptivePortalState current;
    private CaptivePortalState saved;
    private boolean failed;
    private AlertDialog dialog;

    private final CaptivePortalState.Store store = new CaptivePortalState.Store() {
        @Override public String get(String key) {
            return Settings.Global.getString(getContentResolver(), key);
        }

        @Override public boolean put(String key, String value) {
            return Settings.Global.putString(getContentResolver(), key, value);
        }
    };

    private final ContentObserver observer = new ContentObserver(handler) {
        @Override public void onChange(boolean selfChange) {
            if (!visible) return;
            // Coalesce notifications when several keys change together.
            handler.removeCallbacks(reload);
            handler.postDelayed(reload, 80);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.captive_portal);
        findViewById(R.id.root).setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        findViewById(R.id.back).setOnClickListener(v -> finish());
        Configuration config = getResources().getConfiguration();
        buildChoices(config.screenWidthDp / Math.max(1f, config.fontScale) >= 640 ? 2 : 1);
    }

    @Override
    protected void onResume() {
        super.onResume();
        visible = true;
        try {
            for (String key : CaptivePortalState.KEYS) {
                getContentResolver().registerContentObserver(Settings.Global.getUriFor(key), false, observer);
            }
        } catch (RuntimeException ignored) {
            // Resume and explicit saves still refresh the page if observation is restricted.
        }
        refresh();
    }

    @Override
    protected void onPause() {
        visible = false;
        handler.removeCallbacks(reload);
        getContentResolver().unregisterContentObserver(observer);
        saved = null;
        failed = false;
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (dialog != null) dialog.dismiss();
        super.onDestroy();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private int title(Mode mode) {
        return switch (mode) {
            case DEFAULT -> R.string.portal_default;
            case XIAOMI -> R.string.portal_mi;
            case HUAWEI -> R.string.portal_hw;
            case GOOGLE_CN -> R.string.portal_google;
            case CUSTOM -> R.string.portal_custom;
            case OFF -> R.string.portal_off;
            case MIXED -> R.string.portal_mixed;
        };
    }

    private String detail(Mode mode) {
        return switch (mode) {
            case DEFAULT -> getString(R.string.portal_restore);
            case XIAOMI -> CaptivePortalState.MI;
            case HUAWEI -> CaptivePortalState.HW;
            case GOOGLE_CN -> CaptivePortalState.GOOGLE;
            case CUSTOM -> getString(R.string.portal_edit);
            case OFF -> getString(R.string.portal_off_detail);
            case MIXED -> "";
        };
    }

    private void buildChoices(int columns) {
        LinearLayout list = findViewById(R.id.options);
        LinearLayout row = null;
        for (Mode mode : Mode.values()) {
            if (mode == Mode.MIXED) continue;
            if (choices.size() % columns == 0) {
                row = new LinearLayout(this);
                row.setBaselineAligned(false);
                list.addView(row, MATCH_PARENT, WRAP_CONTENT);
            }
            RadioButton button = new RadioButton(this);
            choices.put(mode, button);
            button.setSaveEnabled(false);
            button.setBackgroundResource(R.drawable.option);
            button.setTextColor(getColor(R.color.ink));
            button.setTextSize(16);
            button.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            button.setMinHeight(dp(64));
            button.setPaddingRelative(dp(10), dp(8), dp(10), dp(8));
            String label = getString(title(mode));
            SpannableString text = new SpannableString(label + "\n" + detail(mode));
            int start = label.length() + 1;
            text.setSpan(new RelativeSizeSpan(0.85f), start, text.length(), 0);
            text.setSpan(new ForegroundColorSpan(getColor(R.color.secondary)), start, text.length(), 0);
            button.setText(text);
            button.setOnClickListener(v -> {
                if (mode == Mode.CUSTOM) {
                    // Undo RadioButton's automatic toggle until both addresses are confirmed.
                    select(current.mode());
                    showCustomDialog();
                } else {
                    save(CaptivePortalState.preset(mode));
                }
            });
            row.addView(button, new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f));
        }
    }

    private void select(Mode mode) {
        choices.forEach((choice, button) -> button.setChecked(choice == mode));
    }

    private boolean canWrite() {
        return checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                == PackageManager.PERMISSION_GRANTED;
    }

    private String address(String value) {
        if (current == null) return getString(R.string.unknown);
        return value == null || value.isEmpty() ? getString(R.string.portal_unset) : value;
    }

    private void refresh() {
        try {
            current = CaptivePortalState.read(store);
        } catch (RuntimeException ignored) {
            current = null;
        }
        boolean granted = canWrite();
        boolean enabled = current != null && granted;
        for (RadioButton button : choices.values()) button.setEnabled(enabled);
        findViewById(R.id.options).setAlpha(enabled ? 1f : 0.55f);
        Mode mode = current == null ? null : current.mode();
        select(mode);
        text(R.id.portal_mode, getString(mode == null ? R.string.unknown : title(mode)));
        text(R.id.portal_http, getString(R.string.portal_http, address(current == null ? null : current.http())));
        text(R.id.portal_https, getString(R.string.portal_https, address(current == null ? null : current.https())));
        if (saved != null && !saved.sameAs(current)) saved = null;
        int notice = !granted ? R.string.read_only : current == null ? R.string.read_error
                : failed ? R.string.portal_failed : saved != null ? R.string.portal_saved : 0;
        TextView message = findViewById(R.id.notice);
        message.setVisibility(notice == 0 ? View.GONE : View.VISIBLE);
        if (notice != 0) {
            message.setText(notice);
            message.setTextColor(getColor(saved == null || !enabled ? R.color.hint_ink : R.color.accent));
            message.setBackgroundTintList(getColorStateList(
                    saved == null || !enabled ? R.color.hint_surface : R.color.status_surface));
        }
    }

    private void text(int id, String value) {
        TextView label = findViewById(id);
        if (!value.contentEquals(label.getText())) label.setText(value);
    }

    private void save(CaptivePortalState desired) {
        saved = null;
        try {
            if (canWrite() && desired.save(store)) saved = desired;
        } catch (RuntimeException ignored) {
            // A grant can be revoked while the editor is open.
        }
        failed = saved == null;
        refresh();
        ScrollView scroll = findViewById(R.id.scroll);
        scroll.smoothScrollTo(0, 0);
    }

    private EditText field(LinearLayout form, String protocol, String value) {
        TextView label = new TextView(this);
        label.setText(getString(R.string.portal_field, protocol));
        form.addView(label, MATCH_PARENT, WRAP_CONTENT);
        EditText input = new EditText(this);
        input.setId(View.generateViewId());
        label.setLabelFor(input.getId());
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        input.setTextDirection(View.TEXT_DIRECTION_LTR);
        input.setHint(protocol.toLowerCase(java.util.Locale.ROOT) + "://example.org/generate_204");
        input.setText(value);
        input.setTextSize(15);
        input.setMinHeight(dp(48));
        form.addView(input, MATCH_PARENT, WRAP_CONTENT);
        return input;
    }

    private void showCustomDialog() {
        ScrollView scroll = new ScrollView(this);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(dp(22), dp(12), dp(22), 0);
        scroll.addView(form, MATCH_PARENT, WRAP_CONTENT);
        EditText http = field(form, "HTTP", current.http());
        EditText https = field(form, "HTTPS", current.https());
        http.setImeOptions(EditorInfo.IME_ACTION_NEXT);
        https.setImeOptions(EditorInfo.IME_ACTION_DONE);
        dialog = new AlertDialog.Builder(this)
                .setTitle(R.string.portal_custom)
                .setView(scroll)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.apply, null)
                .show();
        View apply = dialog.getButton(AlertDialog.BUTTON_POSITIVE);
        apply.setOnClickListener(v -> {
            String plain = http.getText().toString();
            String secure = https.getText().toString();
            CaptivePortalState profile = CaptivePortalState.custom(plain, secure);
            if (profile == null) {
                boolean first = !CaptivePortalState.validUrl(plain, false);
                EditText bad = first ? http : https;
                bad.requestFocus();
                bad.setError(getString(R.string.portal_invalid, first ? "http://" : "https://"));
                return;
            }
            dialog.dismiss();
            save(profile);
        });
        https.setOnEditorActionListener((view, action, event) ->
                action == EditorInfo.IME_ACTION_DONE && apply.performClick());
        http.requestFocus();
    }
}
