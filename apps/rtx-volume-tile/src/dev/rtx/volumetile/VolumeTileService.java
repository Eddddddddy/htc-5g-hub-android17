// SPDX-License-Identifier: Apache-2.0
package dev.rtx.volumetile;

import android.app.PendingIntent;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.media.AudioManager;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;
import android.util.Log;

public final class VolumeTileService extends TileService {
    @Override
    public void onClick() {
        Intent intent = new Intent(this, NativeVolumeActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        startActivityAndCollapse(PendingIntent.getActivity(this, 0, intent, PendingIntent.FLAG_IMMUTABLE));
    }

    @Override
    public void onStartListening() {
        Tile tile = getQsTile();
        AudioManager audio = getSystemService(AudioManager.class);
        if (tile == null || audio == null) return;

        try {
            int value = audio.isStreamMute(AudioManager.STREAM_MUSIC)
                    ? 0 : audio.getStreamVolume(AudioManager.STREAM_MUSIC);
            int max = audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
            String label = getString(R.string.tile_label);
            String level = value == 0 ? getString(R.string.muted) : value + "/" + max;
            tile.setLabel(label);
            tile.setSubtitle(level);
            tile.setContentDescription(label);
            tile.setStateDescription(level);
            tile.setIcon(Icon.createWithResource(this, iconFor(value, max)));
            tile.setState(value == 0 ? Tile.STATE_INACTIVE : Tile.STATE_ACTIVE);
            tile.updateTile();
        } catch (RuntimeException e) {
            Log.w("RtxVolumeTile", "Media volume unavailable", e);
        }
    }

    private static int iconFor(int value, int max) {
        if (value == 0) return R.drawable.ic_volume_muted;
        if (value * 3 <= max) return R.drawable.ic_volume_low;
        if (value * 3 <= max * 2) return R.drawable.ic_volume_medium;
        return R.drawable.ic_volume_high;
    }
}
