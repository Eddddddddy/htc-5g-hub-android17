// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;

import static dev.rtx.wifiregion.CaptivePortalState.*;
import static dev.rtx.wifiregion.CaptivePortalState.Mode.*;

public final class CaptivePortalStateTest {
    private static final String MI_HTTP = "http://connect.rom.miui.com/generate_204";
    private static final String HW_HTTP = "http://connectivitycheck.platform.hicloud.com/generate_204";
    private static final String GOOGLE_HTTP = "http://connectivitycheck.gstatic.com/generate_204";
    private static final String HTTP = "http://probe.example.org:8080/check?k=1";
    private static final String HTTPS = "https://secure.example.org:8443/status";
    private static int checks;

    private static void expect(Object expected, Object actual) {
        if (!Objects.equals(expected, actual)) throw new AssertionError("Expected " + expected + ", got " + actual);
        checks++;
    }

    private static class Memory implements Store {
        final Map<String, String> data = new HashMap<>();
        final List<String> writes = new ArrayList<>();

        public String get(String key) {
            if (!KEYS.contains(key)) throw new AssertionError(key);
            return data.get(key);
        }

        public boolean put(String key, String value) {
            if (!KEYS.contains(key)) throw new AssertionError(key);
            writes.add(key);
            if (value == null) data.remove(key);
            else data.put(key, value);
            return true;
        }
    }

    private static void verify(Mode expected, String... values) {
        Memory memory = new Memory();
        for (String key : KEYS) memory.data.put(key, "old");
        CaptivePortalState desired = expected == CUSTOM ? custom(HTTP, HTTPS) : preset(expected);
        expect(true, desired.save(memory));
        expect(6, memory.writes.size());
        expect("captive_portal_mode", memory.writes.get(5));
        for (int i = 0; i < KEYS.size(); i++) expect(values[i], memory.get(KEYS.get(i)));
        CaptivePortalState actual = read(memory);
        expect(expected, actual.mode());
        expect(values[2], actual.http());
        expect(values[3], actual.https());
        expect(true, desired.sameAs(actual));
        expect(true, desired.save(memory));
        expect(6, memory.writes.size());
        for (String key : KEYS) {
            String original = memory.data.put(key, "unexpected");
            CaptivePortalState mixed = read(memory);
            expect(MIXED, mixed.mode());
            expect(false, mixed.save(memory));
            memory.data.put(key, original);
        }
        expect(true, preset(DEFAULT).save(memory));
        expect(DEFAULT, read(memory).mode());
        expect(null, read(memory).http());
        expect(null, read(memory).https());
        for (String key : KEYS) expect(null, memory.get(key));
    }

    private static void profiles() {
        expect(List.of("captive_portal_mode", "captive_portal_use_https", "captive_portal_http_url",
                "captive_portal_https_url", "captive_portal_fallback_url", "captive_portal_other_fallback_urls"), KEYS);
        verify(DEFAULT, null, null, null, null, null, null);
        verify(OFF, "0", null, null, null, null, null);
        verify(XIAOMI, "1", "1", MI_HTTP, "https://connect.rom.miui.com/generate_204", HW_HTTP, GOOGLE_HTTP);
        verify(HUAWEI, "1", "1", HW_HTTP, "https://connectivitycheck.platform.hicloud.com/generate_204",
                MI_HTTP, GOOGLE_HTTP);
        verify(GOOGLE_CN, "1", "1", GOOGLE_HTTP, "https://connectivitycheck.gstatic.com/generate_204",
                MI_HTTP, HW_HTTP);
        verify(CUSTOM, "1", "1", HTTP, HTTPS, HTTP, null);
        Memory memory = new Memory();
        expect(DEFAULT, read(memory).mode());
        memory.data.put("captive_portal_mode", "1");
        expect(MIXED, read(memory).mode());
        memory.data.put("captive_portal_mode", "");
        expect(MIXED, read(memory).mode());
        expect(true, preset(XIAOMI).save(memory));
        memory.data.put("captive_portal_use_https", "0");
        expect(MIXED, read(memory).mode());
        memory.data.put("captive_portal_use_https", "1");
        memory.data.remove("captive_portal_other_fallback_urls");
        expect(MIXED, read(memory).mode());
        memory.data.put("captive_portal_fallback_url", MI_HTTP);
        expect(CUSTOM, read(memory).mode());
        memory.data.put("captive_portal_mode", "0");
        expect(MIXED, read(memory).mode());
        expect(true, preset(OFF).save(memory));
        expect(Map.of("captive_portal_mode", "0"), memory.data);
        expect(true, preset(DEFAULT).save(memory));
        expect(Map.of(), memory.data);
        expect(true, custom(HTTP, HTTPS).save(memory));
        memory.data.put("captive_portal_https_url", HTTP);
        expect(MIXED, read(memory).mode());
        memory.data.put("captive_portal_https_url", HTTPS);
        memory.data.put("captive_portal_http_url", "not a URL");
        memory.data.put("captive_portal_fallback_url", "not a URL");
        expect(MIXED, read(memory).mode());
    }

    private static void urls() {
        // Successful literal-address cases use documentation-only IPv4 and IPv6 ranges.
        for (String suffix : new String[] {"example.com", "probe-internal/test", "localhost:1/a",
                "example.com:65535/", "x.y/a%20b?a=1&b=2", "192.0.2.1:80/status",
                "[2001:db8::1]:443/path", "a".repeat(63) + ".example.org", "xn--fsq.example/path"}) {
            expect(true, validUrl("http://" + suffix, false));
            expect(true, validUrl("https://" + suffix, true));
            expect(CUSTOM, custom("http://" + suffix, "https://" + suffix).mode());
        }
        for (String bad : new String[] {null, "", HTTP + " ", HTTPS + "\r\n", "http:/host",
                "HTTP://example.org", "HtTpS://example.org", "ftp://example.org", "https:example.org",
                " http://example.com", "//host", "http://", "https://", "http:///path"}) {
            expect(null, custom(bad, HTTPS));
            expect(null, custom(HTTP, bad));
        }
        expect(null, custom(HTTPS, HTTP));
        expect(null, custom(HTTP, HTTP));
        expect(null, custom(HTTPS, HTTPS));
        for (String suffix : new String[] {"/host", "?x=1", "#host", "user@host", "user:@host", "@host",
                "bad..example", ".example", "-a.example", "host-.com", "bad_name.com", "bad host",
                "a".repeat(64) + ".org", "long.".repeat(55) + "org", "0", "127.1", "256.0.2.1", "0192.0.2.1",
                "[::gg]", "[::1", "[2001:db8::1%25zone]", "host:", "host:0", "host:-1", "host:65536", "host:abc",
                "host:99999999999", "host/a b", "host/\t", "host/\n", "host/\r", "host/\u0000", "host/\u007f",
                "host/\u0085", "host/\u00a0", "host/\u200b", "host/\u202e", "host/\u3000",
                "host/%0d%0A", "host/%00", "host/%7f", "host/#fragment", "host/invalid%", "host\\path"}) {
            expect(false, validUrl("http://" + suffix, false));
            expect(false, validUrl("https://" + suffix, true));
        }
        for (boolean secure : new boolean[] {false, true}) {
            String prefix = secure ? "https://example.org/" : "http://example.org/";
            String longest = prefix + "x".repeat(2048 - prefix.length());
            expect(true, validUrl(longest, secure));
            expect(false, validUrl(longest + "x", secure));
        }
    }

    private static void failures() {
        for (int i = 0; i < KEYS.size(); i++) {
            String failedKey = KEYS.get(i);
            for (boolean exception : new boolean[] {false, true}) {
                Memory memory = new Memory() {
                    @Override public boolean put(String key, String value) {
                        if (failedKey.equals(key)) {
                            if (exception) throw new SecurityException();
                            return false;
                        }
                        return super.put(key, value);
                    }
                };
                expect(false, preset(HUAWEI).save(memory));
                expect(DEFAULT, read(memory).mode());
            }
        }
        Memory changed = new Memory() {
            @Override public boolean put(String key, String value) {
                if ("captive_portal_mode".equals(key)) data.put("captive_portal_http_url", "external");
                return super.put(key, value);
            }
        };
        expect(false, preset(GOOGLE_CN).save(changed));
        expect(Map.of("captive_portal_http_url", "external"), changed.data);
        expect(MIXED, read(changed).mode());
    }

    public static void main(String[] args) {
        profiles();
        urls();
        failures();
        System.out.println("CaptivePortalState: " + checks + " offline assertions passed");
    }
}
