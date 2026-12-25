// SPDX-License-Identifier: Apache-2.0
package dev.rtx.batteryguard;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.TimeUnit;

/** A single read on the screen's worker thread. No persistent receiver or service. */
final class BatterySnapshot {
    static final int MISSING = Integer.MIN_VALUE;
    final ChargeState guard;
    final int percent;
    final int millivolts;
    final int tenthsCelsius;
    final int status;

    BatterySnapshot(Context context) {
        guard = new ChargeState(readProperty());
        Intent battery = null;
        try {
            battery = context.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        } catch (RuntimeException ignored) {
            // BatteryManager may still be available during a system service restart.
        }
        BatteryManager manager = context.getSystemService(BatteryManager.class);
        int level = property(manager, BatteryManager.BATTERY_PROPERTY_CAPACITY);
        if (level < 0 || level > 100) {
            int raw = extra(battery, BatteryManager.EXTRA_LEVEL);
            int scale = extra(battery, BatteryManager.EXTRA_SCALE);
            level = raw >= 0 && raw <= scale && scale > 0 ? Math.round(100f * raw / scale) : guard.capacity;
        }
        percent = level;
        int state = property(manager, BatteryManager.BATTERY_PROPERTY_STATUS);
        status = state > BatteryManager.BATTERY_STATUS_UNKNOWN ? state : extra(battery, BatteryManager.EXTRA_STATUS);
        millivolts = extra(battery, BatteryManager.EXTRA_VOLTAGE);
        tenthsCelsius = extra(battery, BatteryManager.EXTRA_TEMPERATURE);
    }

    private static int extra(Intent intent, String key) {
        return intent == null ? MISSING : intent.getIntExtra(key, MISSING);
    }

    private static int property(BatteryManager manager, int key) {
        try {
            return manager == null ? MISSING : manager.getIntProperty(key);
        } catch (RuntimeException ignored) {
            return MISSING;
        }
    }

    // android.os.SystemProperties is hidden. Use the fixed read-only command without a shell.
    private static String readProperty() {
        Process child = null;
        try {
            child = new ProcessBuilder("/system/bin/getprop", ChargeState.PROPERTY).start();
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
