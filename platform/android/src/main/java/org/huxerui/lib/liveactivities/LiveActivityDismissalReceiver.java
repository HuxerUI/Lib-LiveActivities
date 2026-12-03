package org.huxerui.lib.liveactivities;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** Receives the library's private PendingIntent for a user-dismissed notification. */
public final class LiveActivityDismissalReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        LiveActivitiesModule.dismiss(context, intent);
    }
}
