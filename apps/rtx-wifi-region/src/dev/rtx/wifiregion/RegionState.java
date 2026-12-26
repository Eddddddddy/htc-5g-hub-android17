// SPDX-License-Identifier: Apache-2.0
package dev.rtx.wifiregion;

import java.util.Locale;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Global setting and read-only daemon snapshot. No Android dependencies. */
final class RegionState {
    static final String KEY = "rtx_wifi_country_code";
    static final String PROPERTY = "rtx.wifi.region.state";
    static final String AUTO = "AUTO";
    static final String UNKNOWN = "UNKNOWN";
    static final String[] OPTIONS = {AUTO, "CN", "US", "JP", "GB", "DE", "HK", "TW", "SG"};
    // Pin ISO 3166-1 alpha-2 across ROMs. The host test checks all 676 pairs against JDK 21.
    private static final Set<String> COUNTRIES = Set.of((
            "AD AE AF AG AI AL AM AO AQ AR AS AT AU AW AX AZ BA BB BD BE BF BG BH BI BJ BL BM BN BO "
            + "BQ BR BS BT BV BW BY BZ CA CC CD CF CG CH CI CK CL CM CN CO CR CU CV CW CX CY CZ DE DJ "
            + "DK DM DO DZ EC EE EG EH ER ES ET FI FJ FK FM FO FR GA GB GD GE GF GG GH GI GL GM GN GP "
            + "GQ GR GS GT GU GW GY HK HM HN HR HT HU ID IE IL IM IN IO IQ IR IS IT JE JM JO JP KE KG "
            + "KH KI KM KN KP KR KW KY KZ LA LB LC LI LK LR LS LT LU LV LY MA MC MD ME MF MG MH MK ML "
            + "MM MN MO MP MQ MR MS MT MU MV MW MX MY MZ NA NC NE NF NG NI NL NO NP NR NU NZ OM PA PE "
            + "PF PG PH PK PL PM PN PR PS PT PW PY QA RE RO RS RU RW SA SB SC SD SE SG SH SI SJ SK SL "
            + "SM SN SO SR SS ST SV SX SY SZ TC TD TF TG TH TJ TK TL TM TN TO TR TT TV TW TZ UA UG UM "
            + "US UY UZ VA VC VE VG VI VN VU WF WS YE YT ZA ZM ZW").split(" "));
    private static final Pattern LETTERS = Pattern.compile("[A-Za-z]{2}");
    private static final Pattern REPORT = Pattern.compile(
            "(auto|override|pending|error):cfg=(AUTO|[A-Z]{2}):active=(UNKNOWN|[A-Z]{2})"
            + ":ch24=(UNKNOWN|1-11|1-13|1-14):err=([A-Za-z0-9_.+-]+)");

    enum Status { MISSING, INVALID, STALE, PENDING, ERROR, UNCONFIRMED, AUTOMATIC, OVERRIDE }

    final String mode;
    final String cfg;
    final String active;
    final String ch24;
    final String err;

    private RegionState(String mode, String cfg, String active, String ch24, String err) {
        this.mode = mode;
        this.cfg = cfg;
        this.active = active;
        this.ch24 = ch24;
        this.err = err;
    }

    // Check ASCII first. Unicode case conversion can turn non-ASCII input into a real code.
    static String custom(String input) {
        if (input == null || !LETTERS.matcher(input).matches()) return null;
        String code = input.toUpperCase(Locale.ROOT);
        return COUNTRIES.contains(code) ? code : null;
    }

    static boolean validConfig(String value) {
        return AUTO.equals(value) || (value != null && COUNTRIES.contains(value));
    }

    static String target(String stored) {
        return validConfig(stored) ? stored : AUTO;
    }

    // Reference ranges for the picker only. Never fill in a missing daemon reading.
    static String channels(String code) {
        if (code == null) return UNKNOWN;
        return switch (code) {
            case "US", "TW" -> "1-11";
            case "CN", "GB", "DE", "HK", "SG" -> "1-13";
            case "JP" -> "1-14";
            default -> UNKNOWN;
        };
    }

    static RegionState parse(String raw) {
        if (raw == null || raw.isBlank()) return unavailable("");
        Matcher m = REPORT.matcher(raw.strip());
        if (!m.matches() || !validConfig(m.group(2))
                || !(UNKNOWN.equals(m.group(3)) || COUNTRIES.contains(m.group(3)))) {
            return unavailable("invalid");
        }
        return new RegionState(m.group(1), m.group(2), m.group(3), m.group(4), m.group(5));
    }

    private static RegionState unavailable(String mode) {
        return new RegionState(mode, UNKNOWN, UNKNOWN, UNKNOWN, "none");
    }

    Status status(String target) {
        if (mode.isEmpty()) return Status.MISSING;
        if ("invalid".equals(mode)) return Status.INVALID;
        if (!cfg.equals(target)) return Status.STALE;
        if ("error".equals(mode) || !"none".equals(err)) return Status.ERROR;
        if ("pending".equals(mode)) return Status.PENDING;
        if (UNKNOWN.equals(active)) return Status.UNCONFIRMED;
        if ("auto".equals(mode) && AUTO.equals(cfg)) return Status.AUTOMATIC;
        if ("override".equals(mode) && cfg.equals(active)) return Status.OVERRIDE;
        return Status.UNCONFIRMED;
    }
}
