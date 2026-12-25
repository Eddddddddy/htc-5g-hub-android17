// SPDX-License-Identifier: Apache-2.0
package dev.rtx.volumetile;

import java.lang.reflect.Method;

/** Exercise the production icon selector without starting an Android component. */
public final class VolumeTileTest {
    public static void main(String[] args) throws Exception {
        Method icon = VolumeTileService.class.getDeclaredMethod("iconFor", int.class, int.class);
        icon.setAccessible(true);
        int[][] cases = {
            {0, 15, R.drawable.ic_volume_muted}, {1, 15, R.drawable.ic_volume_low},
            {5, 15, R.drawable.ic_volume_low}, {6, 15, R.drawable.ic_volume_medium},
            {10, 15, R.drawable.ic_volume_medium}, {11, 15, R.drawable.ic_volume_high},
            {15, 15, R.drawable.ic_volume_high}, {3, 10, R.drawable.ic_volume_low},
            {4, 10, R.drawable.ic_volume_medium}, {7, 10, R.drawable.ic_volume_high}
        };
        for (int[] c : cases) {
            if ((int) icon.invoke(null, c[0], c[1]) != c[2]) {
                throw new AssertionError("Wrong icon for " + c[0] + "/" + c[1]);
            }
        }
        System.out.println("Volume tile: " + cases.length + " icon cases passed");
    }
}
