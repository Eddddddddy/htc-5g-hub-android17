// SPDX-License-Identifier: Apache-2.0
package dev.rtx.batteryguard;

/** The v10 contract. No Android dependencies, so parsing and scheduling can be tested offline. */
final class ChargeState {
    static final String LIMIT = "rtx_charge_limit";
    static final String DAYS = "rtx_charge_maint_days";
    static final String NOW = "rtx_charge_maint_now";
    static final String PROPERTY = "rtx.charge.state";
    static final int[] LIMITS = {60, 70, 80, 90, 100};
    static final int[] INTERVALS = {0, 7, 14, 30};
    static final int DEFAULT_LIMIT = 70;
    static final int DEFAULT_DAYS = 14;
    static final int UNKNOWN = -1;
    private static final long DAY = 86_400L;
    enum Operation { BYPASS, HOLD, STOPPING, CHARGING, READY, IDLE, UNLIMITED, MAINTENANCE, ERROR, UNAVAILABLE }

    final String mode;
    int limit = UNKNOWN;
    int resume = UNKNOWN;
    int passThrough = UNKNOWN;
    int capacity = UNKNOWN;
    int chargingEnabled = UNKNOWN;
    int maintenance = UNKNOWN;
    int days = UNKNOWN;
    long last = UNKNOWN;

    ChargeState(String raw) {
        String[] parts = (raw == null ? "" : raw.trim()).split(":", -1);
        mode = parts[0];
        for (int i = 1; i < parts.length; i++) {
            int separator = parts[i].indexOf('=');
            if (separator < 1) continue;
            String key = parts[i].substring(0, separator);
            String value = parts[i].substring(separator + 1);
            switch (key) {
                case "lim" -> limit = bounded(value, 100);
                case "res" -> resume = bounded(value, 100);
                case "pt" -> passThrough = bounded(value, 1);
                case "cap" -> capacity = bounded(value, 100);
                case "chg" -> chargingEnabled = bounded(value, 1);
                case "maint" -> maintenance = bounded(value, 1);
                case "days" -> days = option(value, INTERVALS, UNKNOWN);
                case "last" -> {
                    try {
                        long seconds = Long.parseLong(value);
                        // Zero means no calibration. Reject millisecond timestamps and invalid dates.
                        last = seconds >= 0 && seconds <= 253402300799L ? seconds : UNKNOWN;
                    } catch (NumberFormatException ignored) {
                        last = UNKNOWN;
                    }
                }
            }
        }
    }

    private static int bounded(String value, int maximum) {
        try {
            int number = Integer.parseInt(value);
            return number >= 0 && number <= maximum ? number : UNKNOWN;
        } catch (NumberFormatException ignored) {
            return UNKNOWN;
        }
    }

    static int option(String raw, int[] options, int fallback) {
        for (int option : options) {
            if (Integer.toString(option).equals(raw)) return option;
        }
        return fallback;
    }

    boolean maintaining() {
        return maintenance == 1 || "maint".equals(mode) || "maintenance".equals(mode);
    }

    Operation operation() {
        if ("error".equals(mode)) return Operation.ERROR;
        if (maintaining()) return Operation.MAINTENANCE;
        if (limit == 100 || limit == 0) return Operation.UNLIMITED;
        return switch (mode) {
            case "disabled", "off" -> Operation.UNLIMITED;
            case "idle" -> Operation.IDLE;
            case "hold" -> chargingEnabled == 1 ? Operation.STOPPING
                    : passThrough == 1 ? Operation.BYPASS : Operation.HOLD;
            case "charge", "charging" -> chargingEnabled == 0 ? Operation.READY : Operation.CHARGING;
            default -> Operation.UNAVAILABLE;
        };
    }

    int nextRequest(boolean requestedNow) {
        return requestedNow || maintaining() ? 0 : 1;
    }

    boolean pending(int requestedLimit, int requestedDays, boolean requestedNow) {
        return (limit != UNKNOWN && limit != requestedLimit)
                || (days != UNKNOWN && days != requestedDays)
                || (requestedNow && !maintaining());
    }

    int remaining(long nowSeconds, int configuredDays) {
        if (last <= 0 || last > nowSeconds || configuredDays <= 0) return UNKNOWN;
        int interval = days == UNKNOWN ? configuredDays : days;
        if (interval == 0) return UNKNOWN;
        long seconds = last + interval * DAY - nowSeconds;
        return seconds <= 0 ? 0 : (int) ((seconds + DAY - 1) / DAY);
    }
}
