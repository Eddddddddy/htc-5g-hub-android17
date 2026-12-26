// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import java.util.Arrays;
import java.util.Locale;
import java.util.Objects;
import java.util.Set;

import static dev.rtx.wifiregion.RegionState.*;
import static dev.rtx.wifiregion.RegionState.Status.*;

public final class RegionStateTest {
    private static int checks;
    private static final String CN = "override:cfg=CN:active=CN:ch24=1-13:err=none";
    private static final String DEFAULT = "auto:cfg=AUTO:active=US:ch24=1-11:err=none";

    private static void expect(Object expected, Object actual) {
        if (!Objects.equals(expected, actual)) {
            throw new AssertionError("Expected " + expected + ", got " + actual);
        }
        checks++;
    }

    private static void configuration() {
        expect("rtx_wifi_country_code", KEY);
        expect("rtx.wifi.region.state", PROPERTY);
        expect("AUTO", target(null));
        expect(true, validConfig("AUTO"));
        expect(null, custom("AUTO"));
        expect("[AUTO, CN, US, JP, GB, DE, HK, TW, SG]", Arrays.toString(OPTIONS));
        String[] ranges = {"UNKNOWN", "1-13", "1-11", "1-14", "1-13", "1-13", "1-13", "1-11", "1-13"};
        for (int i = 0; i < OPTIONS.length; i++) {
            expect(OPTIONS[i], target(OPTIONS[i]));
            expect(ranges[i], channels(OPTIONS[i]));
        }
        expect("UNKNOWN", channels(null));
        expect("UNKNOWN", channels("FR"));
        for (String raw : new String[] {null, "", "A", "ABC", "auto", "00", "ZZ", "AA", "XX", "EU",
                "UK", "XK", "UN", "1A", "C0", "C!", " CN", "US ", "CN\n", "U S", "ＣＮ", "中国",
                "ß", "ıN", "ſG", "CN:cfg=JP", "US\u0000", "ZZ".toLowerCase(Locale.ROOT)}) {
            expect(null, custom(raw));
            expect(false, validConfig(raw));
            expect("AUTO", target(raw));
        }
        expect(false, validConfig("cn"));
        expect("AUTO", target("cn"));
        Locale previous = Locale.getDefault();
        try {
            Locale.setDefault(Locale.forLanguageTag("tr-TR"));
            Set<String> countries = Set.of(Locale.getISOCountries());
            expect(249, countries.size());
            for (char a = 'A'; a <= 'Z'; a++) {
                for (char b = 'A'; b <= 'Z'; b++) {
                    String code = "" + a + b;
                    boolean iso = countries.contains(code);
                    expect(iso, validConfig(code));
                    expect(iso ? code : AUTO, target(code));
                    expect(iso ? code : null, custom(code.toLowerCase(Locale.ROOT)));
                    expect(iso ? code : null, custom("" + a + Character.toLowerCase(b)));
                    expect(iso ? OVERRIDE : INVALID, parse(CN.replace("CN", code)).status(code));
                    expect(iso ? AUTOMATIC : INVALID, parse(DEFAULT.replace("US", code)).status(AUTO));
                }
            }
            expect("IN", custom("in"));
        } finally {
            Locale.setDefault(previous);
        }
    }

    private static void reports() {
        RegionState s = parse(CN + "\n");
        expect("override", s.mode);
        expect("CN", s.cfg);
        expect("CN", s.active);
        expect("1-13", s.ch24);
        expect("none", s.err);
        expect(OVERRIDE, s.status("CN"));
        expect(STALE, s.status("JP"));
        expect(STALE, s.status(AUTO));
        expect(AUTOMATIC, parse(DEFAULT).status(AUTO));
        expect(STALE, parse(DEFAULT).status("US"));
        expect("1-11", parse(DEFAULT).ch24);
        expect("1-14", parse(CN.replace("CN", "JP").replace("1-13", "1-14")).ch24);
        expect(OVERRIDE, parse(CN.replace("CN", "FR")).status("FR"));
        expect("1-11", parse(CN.replace("1-13", "1-11")).ch24);
        expect("UNKNOWN", parse(CN.replace("1-13", "UNKNOWN")).ch24);
        expect(UNCONFIRMED, parse(DEFAULT.replace("active=US", "active=UNKNOWN")).status(AUTO));
        expect(UNCONFIRMED, parse(CN.replace("active=CN", "active=US")).status("CN"));
        expect(UNCONFIRMED, parse(CN.replace("override", "auto")).status("CN"));
        expect(UNCONFIRMED, parse(DEFAULT.replace("auto", "override")).status(AUTO));
        RegionState pending = parse("pending:cfg=JP:active=TW:ch24=1-11:err=none");
        expect(PENDING, pending.status("JP"));
        expect("TW", pending.active);
        expect("1-11", pending.ch24);
        expect(PENDING, parse("pending:cfg=AUTO:active=UNKNOWN:ch24=UNKNOWN:err=none").status(AUTO));
        RegionState error = parse("error:cfg=DE:active=UNKNOWN:ch24=UNKNOWN:err=wifi_off-2");
        expect(ERROR, error.status("DE"));
        expect("wifi_off-2", error.err);
        expect(STALE, error.status("HK"));
        expect(ERROR, parse(CN.replace("none", "-1")).status("CN"));
        expect(ERROR, parse(CN.replace("override", "error")).status("CN"));
        for (String missing : new String[] {null, "", "   ", "\n"}) {
            expect(MISSING, parse(missing).status(AUTO));
            expect("UNKNOWN", parse(missing).ch24);
        }
        for (String bad : new String[] {"garbage", "pending", "auto:cfg=AUTO", CN + ":cfg=US",
                CN.replace("cfg=CN", "cfg=ZZ"), CN.replace("active=CN", "active=00"),
                CN.replace("active=CN", "active=ZZ"), CN.replace("CN", "cn"), CN.replace("1-13", "1-12"),
                CN.replace("1-13", "13"), CN.replace("cfg", "active"), CN.replace("active", "state"),
                CN.replace("override", "enabled"), CN.replace("none", ""), CN.replace("none", "two words"),
                CN.replace("none", "bad\ncode"), CN.replace("active=CN", "active=AUTO"),
                CN.replace("cfg=CN", "cfg=UNKNOWN"), CN + ":", CN + "\n" + DEFAULT}) {
            RegionState broken = parse(bad);
            expect(INVALID, broken.status("CN"));
            expect("UNKNOWN", broken.active);
            expect("UNKNOWN", broken.ch24);
        }
    }

    public static void main(String[] args) {
        configuration();
        reports();
        System.out.println("RegionState: " + checks + " offline assertions passed");
    }
}
