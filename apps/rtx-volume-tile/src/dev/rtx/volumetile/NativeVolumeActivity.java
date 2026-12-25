// SPDX-License-Identifier: Apache-2.0
package dev.rtx.volumetile;

import android.app.Activity;
import android.content.Intent;
import android.media.AudioManager;
import android.os.Bundle;
import android.provider.Settings;
import android.service.quicksettings.TileService;
import android.util.Log;

/** A windowless target for the tile's click PendingIntent and SystemUI's long press. */
public final class NativeVolumeActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        try {
            if (TileService.ACTION_QS_TILE_PREFERENCES.equals(getIntent().getAction())) {
                startActivity(new Intent(Settings.ACTION_SOUND_SETTINGS)
                        .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            } else {
                getSystemService(AudioManager.class).adjustStreamVolume(
                        AudioManager.STREAM_MUSIC, AudioManager.ADJUST_SAME, AudioManager.FLAG_SHOW_UI);
            }
        } catch (RuntimeException e) {
            Log.w("RtxVolumeTile", "System volume controls unavailable", e);
        } finally {
            finish();
        }
    }
}
