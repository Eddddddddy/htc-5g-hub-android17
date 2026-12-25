// SPDX-License-Identifier: Apache-2.0
package dev.rtx.batteryguard;

import java.util.Arrays;
import java.util.Objects;

import static dev.rtx.batteryguard.ChargeState.*;
import static dev.rtx.batteryguard.ChargeState.Operation.*;

public final class ChargeStateTest {
    private static int checks;

    private static void expect(Object expected, Object actual) {
        if (!Objects.equals(expected, actual)) {
            throw new AssertionError("Expected " + expected + ", got " + actual);
        }
        checks++;
    }

    public static void main(String[] args) {
        expect("rtx_charge_limit", LIMIT);
        expect("rtx_charge_maint_days", DAYS);
        expect("rtx_charge_maint_now", NOW);
        expect("rtx.charge.state", PROPERTY);
        expect("[60, 70, 80, 90, 100]", Arrays.toString(LIMITS));
        expect("[0, 7, 14, 30]", Arrays.toString(INTERVALS));
        for (int n : LIMITS) expect(n, option(Integer.toString(n), LIMITS, DEFAULT_LIMIT));
        for (int n : INTERVALS) expect(n, option(Integer.toString(n), INTERVALS, DEFAULT_DAYS));
        for (String raw : new String[] {null, "", "1.0", "-1", "95", "x"}) {
            expect(70, option(raw, LIMITS, DEFAULT_LIMIT));
            expect(14, option(raw, INTERVALS, DEFAULT_DAYS));
        }
        ChargeState sample = new ChargeState("hold:lim=70:res=65:pt=1:cap=100:chg=0:maint=0:last=1798180000:days=14");
        expect(BYPASS, sample.operation());
        expect(70, sample.limit);
        expect(65, sample.resume);
        expect(100, sample.capacity);
        expect(1, sample.passThrough);
        expect(0, sample.chargingEnabled);
        expect(0, sample.maintenance);
        expect(14, sample.days);
        expect(1798180000L, sample.last);
        expect(false, sample.pending(70, 14, false));
        expect(true, sample.pending(80, 14, false));
        expect(true, sample.pending(70, 30, false));
        expect(true, sample.pending(70, 14, true));
        expect(1, sample.nextRequest(false));
        expect(0, sample.nextRequest(true));
        long day = 86400;
        expect(14, sample.remaining(sample.last, 14));
        expect(14, sample.remaining(sample.last + day - 1, 14));
        expect(13, sample.remaining(sample.last + day, 14));
        expect(1, sample.remaining(sample.last + day * 14 - 1, 14));
        expect(0, sample.remaining(sample.last + day * 14, 14));
        expect(0, sample.remaining(sample.last + day * 16, 14));
        expect(UNKNOWN, sample.remaining(sample.last - 1, 14));
        expect(UNKNOWN, sample.remaining(sample.last, 0));
        expect(UNKNOWN, new ChargeState("idle:last=0").remaining(sample.last, 14));
        expect((long) UNKNOWN, new ChargeState("idle:last=1798180000000").last);
        expect(7, new ChargeState("charge:last=1798180000").remaining(sample.last, 7));
        expect(UNKNOWN, new ChargeState("charge:last=1798180000:days=0").remaining(sample.last, 7));
        ChargeState active = new ChargeState("charge:cap=66:extra=foo:maint=1:lim=100:chg=1");
        expect(MAINTENANCE, active.operation());
        expect(0, active.nextRequest(true));
        expect(0, active.nextRequest(false));
        expect(MAINTENANCE, new ChargeState("maint:lim=80:cap=71").operation());
        expect(CHARGING, new ChargeState("charge:lim=70:chg=1").operation());
        expect(READY, new ChargeState("charge:lim=70:chg=0").operation());
        expect(IDLE, new ChargeState("idle:lim=70").operation());
        expect(UNLIMITED, new ChargeState("disabled:lim=100").operation());
        expect(UNLIMITED, new ChargeState("charge:lim=100").operation());
        expect(STOPPING, new ChargeState("hold:pt=1:chg=1").operation());
        expect(HOLD, new ChargeState("hold:pt=0:chg=0").operation());
        expect(ERROR, new ChargeState("error:cap").operation());
        expect(UNAVAILABLE, new ChargeState(null).operation());
        expect(UNAVAILABLE, new ChargeState("").operation());
        expect(UNAVAILABLE, new ChargeState("unexpected").operation());
        ChargeState bad = new ChargeState("invalid:bad:lim=-5:days=1:pt=9:cap=300:last=oops:chg=:");
        expect(UNKNOWN, bad.limit);
        expect(UNKNOWN, bad.days);
        expect(UNKNOWN, bad.passThrough);
        expect(UNKNOWN, bad.capacity);
        expect((long) UNKNOWN, bad.last);
        expect(UNKNOWN, bad.chargingEnabled);
        System.out.println("ChargeState: " + checks + " offline assertions passed");
    }
}
