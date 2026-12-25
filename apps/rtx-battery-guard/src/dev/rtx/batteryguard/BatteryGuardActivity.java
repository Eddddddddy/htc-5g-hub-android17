// SPDX-License-Identifier: Apache-2.0
package dev.rtx.batteryguard;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.Typeface;
import android.os.BatteryManager;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.TextView;
import android.widget.Toast;

import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.time.format.FormatStyle;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;

public final class BatteryGuardActivity extends Activity {
    private ScheduledExecutorService polling;
    private RadioGroup limits;
    private RadioGroup intervals;
    private Button maintenance;
    private ChargeState guard = new ChargeState("");
    private boolean cancelRequested;
    private int nextRequest;
    private int systemStatus;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.battery_guard);
        findViewById(R.id.root).setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return insets;
        });
        findViewById(R.id.back).setOnClickListener(v -> finish());
        Configuration config = getResources().getConfiguration();
        if (config.screenWidthDp >= 840 && config.fontScale <= 1.35f) {
            LinearLayout body = findViewById(R.id.body);
            body.setOrientation(LinearLayout.HORIZONTAL);
            findViewById(R.id.status_card).setLayoutParams(new LinearLayout.LayoutParams(0, MATCH_PARENT, 38f));
            LinearLayout.LayoutParams right = new LinearLayout.LayoutParams(0, WRAP_CONTENT, 62f);
            right.setMarginStart(dp(16));
            findViewById(R.id.controls).setLayoutParams(right);
        }
        boolean stack = config.screenWidthDp < 350 || config.fontScale > 1.35f;
        limits = options(R.id.limits, ChargeState.LIMIT, ChargeState.LIMITS, stack);
        intervals = options(R.id.intervals, ChargeState.DAYS, ChargeState.INTERVALS, stack);
        maintenance = findViewById(R.id.maintenance);
        // Honor the displayed action. A daemon reset between polls must not turn Cancel into Start.
        maintenance.setOnClickListener(v -> write(ChargeState.NOW, nextRequest));
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private RadioGroup options(int id, String key, int[] values, boolean stack) {
        RadioGroup group = findViewById(id);
        if (stack) group.setOrientation(LinearLayout.VERTICAL);
        for (int value : values) {
            RadioButton option = new RadioButton(this);
            option.setId(View.generateViewId());
            option.setTag(value);
            option.setSaveEnabled(false);
            option.setButtonDrawable(null);
            option.setBackgroundResource(R.drawable.option);
            option.setTextColor(getColorStateList(R.color.option_text));
            option.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
            option.setTextSize(15);
            option.setGravity(Gravity.CENTER);
            option.setPadding(dp(2), dp(4), dp(2), dp(4));
            option.setMinHeight(dp(48));
            String label = ChargeState.LIMIT.equals(key)
                    ? getString(R.string.percent, value)
                    : value == 0 ? getString(R.string.off) : getString(R.string.interval, value);
            option.setText(label);
            // Programmatic check() during refresh must never write a system setting.
            option.setOnClickListener(v -> write(key, value));
            RadioGroup.LayoutParams lp = stack
                    ? new RadioGroup.LayoutParams(MATCH_PARENT, WRAP_CONTENT)
                    : new RadioGroup.LayoutParams(0, WRAP_CONTENT, 1f);
            if (group.getChildCount() != 0) {
                if (stack) lp.topMargin = dp(4);
                else lp.setMarginStart(dp(5));
            }
            group.addView(option, lp);
        }
        return group;
    }

    @Override
    protected void onResume() {
        super.onResume();
        renderSettings();
        Context context = getApplicationContext();
        ScheduledExecutorService worker = Executors.newSingleThreadScheduledExecutor();
        polling = worker;
        worker.scheduleWithFixedDelay(() -> {
            BatterySnapshot sample = new BatterySnapshot(context);
            runOnUiThread(() -> {
                if (polling == worker) render(sample);
            });
        }, 0, 2, TimeUnit.SECONDS);
    }

    @Override
    protected void onPause() {
        if (polling != null) polling.shutdownNow();
        polling = null;
        super.onPause();
    }

    private boolean canWrite() {
        return checkSelfPermission(Manifest.permission.WRITE_SECURE_SETTINGS)
                == PackageManager.PERMISSION_GRANTED;
    }

    private void write(String key, int value) {
        boolean saved = false;
        if (canWrite()) {
            try {
                saved = Settings.Global.putString(getContentResolver(), key, Integer.toString(value));
            } catch (RuntimeException ignored) {
                // Grants or provider availability can change while the activity is visible.
            }
        }
        if (!saved) {
            Toast.makeText(this, R.string.write_error, Toast.LENGTH_SHORT).show();
        } else if (ChargeState.NOW.equals(key)) {
            cancelRequested = value == 0 && guard.maintaining();
        }
        renderSettings();
    }

    private void render(BatterySnapshot sample) {
        guard = sample.guard;
        systemStatus = sample.status;
        if (!guard.maintaining()) cancelRequested = false;
        String unknown = getString(R.string.unknown);
        text(R.id.level, sample.percent >= 0 ? getString(R.string.percent, sample.percent) : unknown);
        ProgressBar bar = findViewById(R.id.meter);
        bar.setProgress(Math.max(0, sample.percent));
        String voltage = sample.millivolts > 0 ? getString(R.string.volts, sample.millivolts / 1000.0) : unknown;
        String temperature = sample.tenthsCelsius != BatterySnapshot.MISSING
                ? getString(R.string.celsius, sample.tenthsCelsius / 10.0) : unknown;
        text(R.id.telemetry, getString(R.string.telemetry, voltage, temperature, getString(batteryLabel())));
        String applied = "";
        if (guard.limit > 0) {
            applied = guard.resume > 0 && guard.resume < guard.limit
                    ? getString(R.string.effective_pair, guard.limit, guard.resume)
                    : getString(R.string.effective, guard.limit);
        }
        text(R.id.applied, applied);
        String date = guard.last == 0 ? getString(R.string.no_record) : unknown;
        if (guard.last > 0 && guard.last <= Instant.now().getEpochSecond()) {
            date = DateTimeFormatter.ofLocalizedDate(FormatStyle.MEDIUM)
                    .withLocale(getResources().getConfiguration().getLocales().get(0))
                    .withZone(ZoneId.systemDefault()).format(Instant.ofEpochSecond(guard.last));
        }
        text(R.id.last, date);
        renderSettings();
    }

    private void renderSettings() {
        int limit = ChargeState.DEFAULT_LIMIT;
        int days = ChargeState.DEFAULT_DAYS;
        boolean requested = false;
        boolean allowed = canWrite();
        int warning = allowed ? 0 : R.string.read_only;
        try {
            limit = ChargeState.option(Settings.Global.getString(getContentResolver(), ChargeState.LIMIT),
                    ChargeState.LIMITS, ChargeState.DEFAULT_LIMIT);
            days = ChargeState.option(Settings.Global.getString(getContentResolver(), ChargeState.DAYS),
                    ChargeState.INTERVALS, ChargeState.DEFAULT_DAYS);
            requested = "1".equals(Settings.Global.getString(getContentResolver(), ChargeState.NOW));
        } catch (RuntimeException ignored) {
            if (allowed) warning = R.string.read_error;
            allowed = false;
        }
        select(limits, limit, allowed);
        select(intervals, days, allowed);
        maintenance.setEnabled(allowed);
        maintenance.setAlpha(allowed ? 1f : 0.5f);
        nextRequest = guard.nextRequest(requested);
        maintenance.setText(nextRequest == 0 ? R.string.cancel : R.string.start);
        text(R.id.mode, getString(modeLabel(requested)));
        findViewById(R.id.next_row).setVisibility(days == 0 ? View.GONE : View.VISIBLE);
        int left = guard.remaining(Instant.now().getEpochSecond(), days);
        String next = switch (left) {
            case ChargeState.UNKNOWN -> getString(R.string.unknown);
            case 0 -> getString(R.string.due);
            case 1 -> getString(R.string.remaining_one);
            default -> getString(R.string.remaining, left);
        };
        text(R.id.next, guard.maintaining() ? getString(R.string.in_progress) : next);
        if (allowed && (cancelRequested || guard.pending(limit, days, requested))) warning = R.string.pending;
        text(R.id.notice, warning == 0 ? "" : getString(warning));
    }

    private int batteryLabel() {
        return switch (systemStatus) {
            case BatteryManager.BATTERY_STATUS_CHARGING -> R.string.charging;
            case BatteryManager.BATTERY_STATUS_DISCHARGING -> R.string.discharging;
            case BatteryManager.BATTERY_STATUS_FULL -> R.string.full;
            case BatteryManager.BATTERY_STATUS_NOT_CHARGING -> R.string.paused;
            default -> R.string.status_unknown;
        };
    }

    private int modeLabel(boolean requested) {
        return switch (guard.operation()) {
            case MAINTENANCE -> requested ? R.string.maintaining : R.string.automatic;
            case BYPASS -> R.string.bypass;
            case HOLD -> R.string.hold;
            case STOPPING -> R.string.stopping;
            case CHARGING -> R.string.normal;
            case READY -> R.string.ready;
            case IDLE -> R.string.idle;
            case UNLIMITED -> R.string.unlimited;
            case ERROR -> R.string.guard_error;
            case UNAVAILABLE -> R.string.unavailable;
        };
    }

    private void select(RadioGroup group, int value, boolean enabled) {
        group.setAlpha(enabled ? 1f : 0.55f);
        for (int i = 0; i < group.getChildCount(); i++) {
            View option = group.getChildAt(i);
            option.setEnabled(enabled);
            if ((int) option.getTag() == value) group.check(option.getId());
        }
    }

    private void text(int id, String value) {
        TextView label = findViewById(id);
        if (!value.contentEquals(label.getText())) label.setText(value);
        label.setVisibility(value.isEmpty() ? View.GONE : View.VISIBLE);
    }
}
