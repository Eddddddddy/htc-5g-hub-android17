// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import java.net.URI;
import java.net.URISyntaxException;
import java.util.Arrays;
import java.util.List;
import java.util.Objects;
import java.util.regex.Pattern;

/** A complete Settings.Global snapshot. URI parsing never resolves a host. */
final class CaptivePortalState {
    enum Mode { DEFAULT, XIAOMI, HUAWEI, GOOGLE_CN, CUSTOM, OFF, MIXED }

    interface Store {
        String get(String key);
        boolean put(String key, String value);
    }

    static final List<String> KEYS = List.of(
            "captive_portal_mode", "captive_portal_use_https",
            "captive_portal_http_url", "captive_portal_https_url",
            "captive_portal_fallback_url", "captive_portal_other_fallback_urls");
    static final int MAX_URL = 2048;
    static final String MI = "connect.rom.miui.com";
    static final String HW = "connectivitycheck.platform.hicloud.com";
    static final String GOOGLE = "connectivitycheck.gstatic.com";

    private static final Pattern LABEL = Pattern.compile("[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?");
    private static final Pattern ESCAPED_CONTROL = Pattern.compile("(?i)%(?:0[0-9a-f]|1[0-9a-f]|7f)");
    private static final CaptivePortalState DEFAULT = new CaptivePortalState(null, null, null, null, null, null);
    private static final CaptivePortalState OFF = new CaptivePortalState("0", null, null, null, null, null);
    private static final CaptivePortalState XIAOMI = provider(MI, HW, GOOGLE);
    private static final CaptivePortalState HUAWEI = provider(HW, MI, GOOGLE);
    private static final CaptivePortalState GOOGLE_CN = provider(GOOGLE, MI, HW);

    private final String[] values;

    private CaptivePortalState(String... values) {
        this.values = values;
    }

    String http() { return values[2]; }
    String https() { return values[3]; }

    private static CaptivePortalState provider(String primary, String fallback, String other) {
        String path = "/generate_204";
        return new CaptivePortalState("1", "1", "http://" + primary + path, "https://" + primary + path,
                "http://" + fallback + path, "http://" + other + path);
    }

    static CaptivePortalState preset(Mode mode) {
        return switch (mode) {
            case DEFAULT -> DEFAULT;
            case XIAOMI -> XIAOMI;
            case HUAWEI -> HUAWEI;
            case GOOGLE_CN -> GOOGLE_CN;
            case OFF -> OFF;
            default -> throw new IllegalArgumentException("Not a preset");
        };
    }

    static CaptivePortalState custom(String http, String https) {
        if (!validUrl(http, false) || !validUrl(https, true)) return null;
        return new CaptivePortalState("1", "1", http, https, http, null);
    }

    static boolean validUrl(String url, boolean secure) {
        if (url == null || url.length() > MAX_URL || !url.startsWith(secure ? "https://" : "http://")
                || ESCAPED_CONTROL.matcher(url).find()) return false;
        for (int i = 0; i < url.length(); i++) {
            char c = url.charAt(i);
            if (Character.isWhitespace(c) || Character.isSpaceChar(c) || Character.isISOControl(c)
                    || Character.getType(c) == Character.FORMAT) return false;
        }
        try {
            URI uri = new URI(url).parseServerAuthority();
            String host = uri.getHost();
            String authority = uri.getRawAuthority();
            if (host == null || host.isEmpty() || host.length() > 253 || uri.getRawUserInfo() != null
                    || uri.getRawFragment() != null || authority.endsWith(":") || authority.contains("%")
                    || uri.getPort() == 0 || uri.getPort() > 65535) return false;
            // URI already validated the bracketed IPv6 literal.
            if (host.startsWith("[") && host.endsWith("]")) return true;
            String[] labels = host.split("\\.", -1);
            for (String label : labels) {
                if (!LABEL.matcher(label).matches()) return false;
            }
            if (host.matches("[0-9.]+")) {
                if (labels.length != 4) return false;
                for (String part : labels) {
                    if (part.length() > 3 || (part.length() > 1 && part.startsWith("0"))
                            || Integer.parseInt(part) > 255) return false;
                }
            }
            return true;
        } catch (URISyntaxException e) {
            return false;
        }
    }

    boolean sameAs(CaptivePortalState other) {
        return other != null && Arrays.equals(values, other.values);
    }

    Mode mode() {
        if (sameAs(DEFAULT)) return Mode.DEFAULT;
        if (sameAs(OFF)) return Mode.OFF;
        if (sameAs(XIAOMI)) return Mode.XIAOMI;
        if (sameAs(HUAWEI)) return Mode.HUAWEI;
        if (sameAs(GOOGLE_CN)) return Mode.GOOGLE_CN;
        return sameAs(custom(http(), https())) ? Mode.CUSTOM : Mode.MIXED;
    }

    static CaptivePortalState read(Store store) {
        String[] values = new String[KEYS.size()];
        for (int i = 0; i < values.length; i++) values[i] = store.get(KEYS.get(i));
        return new CaptivePortalState(values);
    }

    // Settings writes are not atomic. Change mode last and verify the complete result.
    boolean save(Store store) {
        if (mode() == Mode.MIXED) return false;
        CaptivePortalState before = read(store);
        int i = values.length - 1;
        try {
            for (; i >= 0; i--) {
                if (!Objects.equals(before.values[i], values[i]) && !store.put(KEYS.get(i), values[i])) break;
            }
            if (i < 0 && sameAs(read(store))) return true;
        } catch (RuntimeException ignored) {
            // A permission or provider failure can happen between any two writes.
        }
        // Restore only our own changes. Never replace an intervening third-party value.
        for (int j = Math.max(i, 0); j < values.length; j++) {
            if (Objects.equals(before.values[j], values[j])) continue;
            String key = KEYS.get(j);
            try {
                if (Objects.equals(store.get(key), values[j])) store.put(key, before.values[j]);
            } catch (RuntimeException ignored) {
                // Best effort. The screen will read the actual six values again.
            }
        }
        return false;
    }
}
