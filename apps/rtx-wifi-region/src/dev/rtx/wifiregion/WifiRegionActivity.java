// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputFilter;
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

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;
import static dev.rtx.wifiregion.RegionState.AUTO;
import static dev.rtx.wifiregion.RegionState.OPTIONS;
import static dev.rtx.wifiregion.RegionState.UNKNOWN;

public final class WifiRegionActivity extends Activity {
    private final RadioButton[] choices = new RadioButton[OPTIONS.length + 1];
    private String target = AUTO;
    private RegionState state = RegionState.parse(null);
    private ScheduledExecutorService polling;
    private AlertDialog dialog;
    private boolean readable;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.wifi_region);
        findViewById(R.id.root).setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        findViewById(R.id.back).setOnClickListener(v -> finish());
        Configuration config = getResources().getConfiguration();
        float width = config.screenWidthDp / Math.max(1f, config.fontScale);
        if (width < 520) {
            LinearLayout metrics = findViewById(R.id.metrics);
            metrics.setOrientation(LinearLayout.VERTICAL);
            for (int i = 0; i < metrics.getChildCount(); i++) {
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT);
                if (i > 0) lp.topMargin = dp(8);
                metrics.getChildAt(i).setLayoutParams(lp);
            }
        }
        buildChoices(width >= 640 ? 2 : 1);
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private String label(String code) {
        int name = switch (code) {
            case "CN" -> R.string.cn;
            case "US" -> R.string.us;
            case "JP" -> R.string.jp;
            case "GB" -> R.string.gb;
            case "DE" -> R.string.de;
            case "HK" -> R.string.hk;
            case "TW" -> R.string.tw;
            case "SG" -> R.string.sg;
            default -> 0;
        };
        if (AUTO.equals(code)) return getString(R.string.auto);
        if (UNKNOWN.equals(code)) return getString(R.string.unknown);
        return name == 0 ? code : getString(R.string.region, code, getString(name));
    }

    private void buildChoices(int columns) {
        LinearLayout list = findViewById(R.id.options);
        LinearLayout row = null;
        for (int i = 0; i < choices.length; i++) {
            if (i % columns == 0) {
                row = new LinearLayout(this);
                row.setBaselineAligned(false);
                list.addView(row, MATCH_PARENT, WRAP_CONTENT);
            }
            RadioButton button = new RadioButton(this);
            choices[i] = button;
            button.setSaveEnabled(false);
            button.setBackgroundResource(R.drawable.option);
            button.setTextColor(getColor(R.color.ink));
            button.setTextSize(16);
            button.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            button.setMinHeight(dp(64));
            button.setPaddingRelative(dp(10), dp(8), dp(10), dp(8));
            if (i < OPTIONS.length) {
                String code = OPTIONS[i];
                String detail = AUTO.equals(code) ? getString(R.string.follow)
                        : getString(R.string.range, range(RegionState.channels(code)));
                describe(button, label(code), detail);
                button.setOnClickListener(v -> save(code));
            } else {
                button.setOnClickListener(v -> {
                    // RadioButton checks itself before onClick. Cancel must leave the old choice intact.
                    selectTarget();
                    showCustomDialog();
                });
            }
            row.addView(button, new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1f));
        }
    }

    private void describe(RadioButton button, String title, String detail) {
        SpannableString text = new SpannableString(title + "\n" + detail);
        int start = title.length() + 1;
        text.setSpan(new RelativeSizeSpan(0.85f), start, text.length(), 0);
        text.setSpan(new ForegroundColorSpan(getColor(R.color.secondary)), start, text.length(), 0);
        button.setText(text);
    }

    private String range(String channels) {
        return UNKNOWN.equals(channels) ? getString(R.string.unknown) : channels.replace('-', '–');
    }

    private void selectTarget() {
        boolean custom = readable;
        for (int i = 0; i < OPTIONS.length; i++) {
            boolean selected = readable && OPTIONS[i].equals(target);
            choices[i].setChecked(selected);
            if (selected) custom = false;
        }
        RadioButton last = choices[OPTIONS.length];
        last.setChecked(custom);
        describe(last, getString(R.string.custom), custom ? target : getString(R.string.hint));
    }

    private void showCustomDialog() {
        EditText input = new EditText(this);
        input.setHint(R.string.hint);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        // Do not truncate pasted text or apply Unicode case folding before validation.
        InputFilter upper = new InputFilter.AllCaps(Locale.ROOT);
        input.setFilters(new InputFilter[] {(source, start, end, dest, dstart, dend) -> {
            for (int i = start; i < end; i++) {
                if (source.charAt(i) > 127) return null;
            }
            return upper.filter(source, start, end, dest, dstart, dend);
        }});
        if (choices[OPTIONS.length].isChecked()) {
            input.setText(target);
            input.selectAll();
        }
        input.setImeOptions(EditorInfo.IME_ACTION_DONE);
        LinearLayout frame = new LinearLayout(this);
        frame.setPadding(dp(22), dp(8), dp(22), 0);
        frame.addView(input, MATCH_PARENT, WRAP_CONTENT);
        dialog = new AlertDialog.Builder(this)
                .setTitle(R.string.custom)
                .setView(frame)
                .setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(R.string.apply, null)
                .show();
        View apply = dialog.getButton(AlertDialog.BUTTON_POSITIVE);
        apply.setOnClickListener(v -> {
            String code = RegionState.custom(input.getText().toString());
            if (code == null) {
                input.setError(getString(R.string.invalid_code));
                return;
            }
            dialog.dismiss();
            save(code);
        });
        input.setOnEditorActionListener((view, action, event) ->
                action == EditorInfo.IME_ACTION_DONE && apply.performClick());
        input.requestFocus();
    }

    private boolean canWrite() {
        return checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                == PackageManager.PERMISSION_GRANTED;
    }

    private void loadTarget(boolean failedWrite) {
        int warning = failedWrite ? R.string.write_error : 0;
        boolean granted = canWrite();
        try {
            String stored = Settings.Global.getString(getContentResolver(), RegionState.KEY);
            readable = true;
            target = RegionState.target(stored);
            if (!failedWrite && stored != null && !RegionState.validConfig(stored)) warning = R.string.bad_config;
        } catch (RuntimeException ignored) {
            readable = false;
            warning = R.string.read_error;
        }
        if (!granted) warning = R.string.read_only;
        for (RadioButton choice : choices) choice.setEnabled(granted && readable);
        findViewById(R.id.options).setAlpha(granted && readable ? 1f : 0.55f);
        selectTarget();
        text(R.id.notice, warning == 0 ? "" : getString(warning));
        render();
    }

    private void save(String code) {
        boolean saved = false;
        if (readable && canWrite() && RegionState.validConfig(code)) {
            try {
                saved = Settings.Global.putString(getContentResolver(), RegionState.KEY, code);
            } catch (RuntimeException ignored) {
                // The grant or provider can disappear between checking and writing.
            }
        }
        loadTarget(!saved);
        ScrollView scroll = findViewById(R.id.scroll);
        scroll.smoothScrollTo(0, 0);
        if (saved) poll();
    }

    private void render() {
        text(R.id.target, label(readable ? target : UNKNOWN));
        text(R.id.active, label(state.active));
        text(R.id.channels, range(state.ch24));
        String status = switch (state.status(readable ? target : state.cfg)) {
            case MISSING -> getString(R.string.missing);
            case INVALID -> getString(R.string.invalid);
            case STALE -> getString(R.string.stale);
            case PENDING -> getString(R.string.pending);
            case ERROR -> "none".equals(state.err) ? getString(R.string.error)
                    : getString(R.string.error_code, state.err);
            case UNCONFIRMED -> getString(R.string.unconfirmed);
            case AUTOMATIC -> getString(R.string.automatic);
            case OVERRIDE -> getString(R.string.applied);
        };
        text(R.id.status, status);
    }

    private void text(int id, String value) {
        TextView label = findViewById(id);
        if (!value.contentEquals(label.getText())) label.setText(value);
        label.setVisibility(value.isEmpty() ? View.GONE : View.VISIBLE);
    }

    @Override
    protected void onResume() {
        super.onResume();
        loadTarget(false);
        poll();
    }

    // One immediate read and five retries. Superseded callbacks must not repaint a new selection.
    private void poll() {
        if (polling != null) polling.shutdownNow();
        ScheduledExecutorService worker = Executors.newSingleThreadScheduledExecutor();
        polling = worker;
        for (int second = 0; second <= 5; second++) {
            worker.schedule(() -> {
                RegionState snapshot = RegionState.parse(readProperty());
                runOnUiThread(() -> {
                    if (polling != worker) return;
                    state = snapshot;
                    render();
                });
            }, second, TimeUnit.SECONDS);
        }
        worker.shutdown(); // Drain the scheduled reads, then release the thread.
    }

    @Override
    protected void onPause() {
        if (polling != null) polling.shutdownNow();
        polling = null;
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (dialog != null) dialog.dismiss();
        super.onDestroy();
    }

    // android.os.SystemProperties is hidden. Use the fixed read-only command without a shell.
    private static String readProperty() {
        Process child = null;
        try {
            child = new ProcessBuilder("/system/bin/getprop", RegionState.PROPERTY).start();
            try (InputStream input = child.getInputStream()) {
                if (!child.waitFor(1, TimeUnit.SECONDS) || child.exitValue() != 0) return "";
                return new String(input.readNBytes(512), StandardCharsets.UTF_8).trim();
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } catch (IOException | RuntimeException ignored) {
            // The property may not yet exist or the app's SELinux domain may not be allowed to read it.
        } finally {
            if (child != null && child.isAlive()) child.destroyForcibly();
        }
        return "";
    }
}
