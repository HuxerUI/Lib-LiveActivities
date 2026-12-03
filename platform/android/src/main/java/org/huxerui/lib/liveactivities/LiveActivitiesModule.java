package org.huxerui.lib.liveactivities;

import android.app.AppOpsManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.service.notification.StatusBarNotification;
import android.text.format.DateFormat;

import org.huxerui.HuxerUIPlatformChannel;
import org.huxerui.HuxerUIPlatformModule;
import org.huxerui.PlatformPayload;

import java.util.Date;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;

/** Publishes and withdraws the application's Live Activities through the Android notification service. */
public final class LiveActivitiesModule implements HuxerUIPlatformModule {
    /** Creates the application-level platform module on the Android UI thread. */
    public static final class Factory implements HuxerUIPlatformModule.Factory {
        @Override public HuxerUIPlatformModule create(Context context, PlatformPayload options,
                HuxerUIPlatformChannel.Events events) {
            return new LiveActivitiesModule(context.getApplicationContext());
        }
    }

    private static final String CHANNEL_METADATA = "org.huxerui.local_notification.channel_id";
    private static final String ICON_METADATA = "org.huxerui.local_notification.small_icon";
    private static final String TAG_PREFIX = "org.huxerui.lib.liveactivities:";
    private static final String TOKEN = "org.huxerui.lib.liveactivities.token";
    private static final int NOTIFICATION_ID = 1;

    // The system posts asynchronously. Keep the latest submission briefly so an immediate update can follow a start.
    // The platform channel and the receiver both access this map on the main thread.
    private static final long POST_VISIBILITY_WINDOW_MS = 2_000;
    private static final Map<String, Notification> pending = new HashMap<>();
    private static final Map<String, String> withdrawn = new HashMap<>();
    private static final Handler main = new Handler(Looper.getMainLooper());

    private final Context context;
    private final NotificationManager manager;

    private LiveActivitiesModule(Context context) {
        this.context = context;
        manager = context.getSystemService(NotificationManager.class);
    }

    @Override public HuxerUIPlatformChannel.Cancellation invoke(String method, PlatformPayload arguments,
            HuxerUIPlatformChannel.Result result) {
        String status;
        try {
            status = submit(method, arguments.fields());
        } catch (SecurityException exception) {
            status = "unauthorized";
        } catch (IllegalArgumentException exception) {
            status = "invalid-argument";
        } catch (RuntimeException exception) {
            status = "failed";
        }
        result.complete(PlatformPayload.string(status));
        return null;
    }

    @Override public void dispose() {
        // The system owns notifications after submission, including across Runtime shutdown.
    }

    private String submit(String method, Map<String, PlatformPayload> fields) {
        if (manager == null) return "unavailable";
        String tag = TAG_PREFIX + fields.get("id").requireString();
        if (method.equals("end")) {
            Notification existing = current(manager, tag);
            withdraw(manager, tag, existing == null ? null : existing.extras.getString(TOKEN));
            return "accepted";
        }

        Bundle metadata = metadata();
        String channelId = metadata.getString(CHANNEL_METADATA);
        int icon = metadata.getInt(ICON_METADATA);
        if (icon == 0 || (Build.VERSION.SDK_INT >= 26 && (channelId == null || channelId.isEmpty()))) {
            return "unavailable";
        }
        if (!notificationsAllowed()) return "unauthorized";
        int importance = Build.VERSION.SDK_INT >= 26 ? Api26.importance(manager, channelId) : 0;
        if (importance < 0) return "unavailable";
        if (Build.VERSION.SDK_INT >= 26 && importance == NotificationManager.IMPORTANCE_NONE) {
            return "unauthorized";
        }

        Notification existing = current(manager, tag);
        PendingIntent activation;
        PendingIntent dismissal;
        String token;
        if (method.equals("start")) {
            if (existing != null) return "already-active";
            activation = activationIntent(fields.get("url").requireString());
            if (activation == null) return "unavailable";
            token = UUID.randomUUID().toString();
            dismissal = dismissalIntent(tag, token);
        } else if (method.equals("update")) {
            if (existing == null) return "not-found";
            activation = existing.contentIntent;
            dismissal = existing.deleteIntent;
            token = existing.extras.getString(TOKEN);
            if (activation == null || dismissal == null || token == null) return "failed";
        } else {
            return "invalid-argument";
        }

        Notification.Builder builder = Build.VERSION.SDK_INT >= 26 ? Api26.builder(context, channelId)
                : new Notification.Builder(context).setPriority(Notification.PRIORITY_LOW);
        Bundle extras = new Bundle();
        extras.putString(TOKEN, token);

        Long eta = optionalLong(fields.get("eta"));
        Long stale = optionalLong(fields.get("stale"));
        Long progress = optionalLong(fields.get("progress"));
        String stage = fields.get("stage").requireString();
        String etaText = eta == null ? "" : DateFormat.getTimeFormat(context).format(new Date(eta));
        String description = stage.isEmpty() ? etaText : (etaText.isEmpty() ? stage : stage + " · " + etaText);
        builder.setSmallIcon(icon)
                .setContentTitle(fields.get("title").requireString())
                .setContentText(description)
                .setContentIntent(activation)
                .setDeleteIntent(dismissal)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setAutoCancel(false)
                .setShowWhen(false);

        boolean promote = Build.VERSION.SDK_INT >= 36
                && importance > NotificationManager.IMPORTANCE_MIN && Api36.canPromote(context, manager);
        if (promote) {
            Api36.applyPromotion(builder, extras, progress, eta);
        } else if (progress != null) {
            builder.setProgress(100, progress.intValue(), false);
        }
        if (!description.isEmpty() && (!promote || progress == null)) {
            builder.setStyle(new Notification.BigTextStyle().bigText(description));
        }
        if (stale != null && Build.VERSION.SDK_INT >= 26) {
            Api26.setTimeout(builder, Math.max(1, stale - System.currentTimeMillis()));
        }
        Notification notification = builder.setExtras(extras).build();
        if (promote && !Api36.isPromotable(notification)) {
            promote = false;
            Api36.clearPromotion(builder, extras);
            notification = builder.setExtras(extras).build();
        }

        manager.notify(tag, NOTIFICATION_ID, notification);
        pending.put(tag, notification);
        Notification submitted = notification;
        main.postDelayed(() -> {
            if (pending.get(tag) == submitted) pending.remove(tag);
        }, POST_VISIBILITY_WINDOW_MS);
        return promote ? "live" : "notification";
    }

    private boolean notificationsAllowed() {
        if (Build.VERSION.SDK_INT >= 24) return manager.areNotificationsEnabled();
        AppOpsManager appOps = context.getSystemService(AppOpsManager.class);
        if (appOps == null) return false;
        int mode = appOps.checkOpNoThrow("android:post_notification", Process.myUid(), context.getPackageName());
        return mode == AppOpsManager.MODE_ALLOWED || mode == AppOpsManager.MODE_DEFAULT;
    }

    private Bundle metadata() {
        try {
            ApplicationInfo info = context.getPackageManager()
                    .getApplicationInfo(context.getPackageName(), PackageManager.GET_META_DATA);
            return info.metaData == null ? Bundle.EMPTY : info.metaData;
        } catch (PackageManager.NameNotFoundException exception) {
            return Bundle.EMPTY;
        }
    }

    private PendingIntent activationIntent(String url) {
        Intent launcher = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
        if (launcher == null || launcher.getComponent() == null) return null;
        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url))
                .setComponent(launcher.getComponent())
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        return PendingIntent.getActivity(context, 0, intent, PendingIntent.FLAG_IMMUTABLE);
    }

    private PendingIntent dismissalIntent(String tag, String token) {
        Uri identity = new Uri.Builder().scheme("huxerui-live-activity")
                .authority(context.getPackageName()).appendPath(token).build();
        Intent intent = new Intent(context, LiveActivityDismissalReceiver.class)
                .setData(identity).putExtra("tag", tag);
        return PendingIntent.getBroadcast(context, 0, intent, PendingIntent.FLAG_IMMUTABLE);
    }

    static void dismiss(Context context, Intent intent) {
        String tag = intent.getStringExtra("tag");
        Uri identity = intent.getData();
        if (tag == null || !tag.startsWith(TAG_PREFIX) || identity == null) return;
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        if (manager == null) return;

        Notification existing = current(manager, tag);
        String token = identity.getLastPathSegment();
        if (token != null && (existing == null || token.equals(existing.extras.getString(TOKEN)))) {
            // A submitted update may have republished the notification before the delete intent arrived.
            withdraw(manager, tag, token);
        }
    }

    private static void withdraw(NotificationManager manager, String tag, String token) {
        manager.cancel(tag, NOTIFICATION_ID);
        pending.remove(tag);
        if (token == null) return;

        withdrawn.put(tag, token);
        main.postDelayed(() -> {
            if (!token.equals(withdrawn.get(tag))) return;
            Notification active = systemNotification(manager, tag);
            if (active == null || !token.equals(active.extras.getString(TOKEN))) withdrawn.remove(tag);
        }, POST_VISIBILITY_WINDOW_MS);
    }

    private static Notification current(NotificationManager manager, String tag) {
        Notification submitted = pending.get(tag);
        if (submitted != null) return submitted;

        Notification active = systemNotification(manager, tag);
        String token = withdrawn.get(tag);
        if (active != null && token != null && token.equals(active.extras.getString(TOKEN))) return null;
        withdrawn.remove(tag);
        return active;
    }

    private static Notification systemNotification(NotificationManager manager, String tag) {
        for (StatusBarNotification entry : manager.getActiveNotifications()) {
            if (entry.getId() == NOTIFICATION_ID && tag.equals(entry.getTag())) {
                return entry.getNotification();
            }
        }
        return null;
    }

    private static Long optionalLong(PlatformPayload value) {
        return value.isNull() ? null : value.requireInt64();
    }

    private static final class Api26 {
        static int importance(NotificationManager manager, String id) {
            NotificationChannel channel = manager.getNotificationChannel(id);
            if (channel == null) return -1;
            String groupId = channel.getGroup();
            if (Build.VERSION.SDK_INT >= 28 && groupId != null && Api28.isGroupBlocked(manager, groupId)) {
                return NotificationManager.IMPORTANCE_NONE;
            }
            return channel.getImportance();
        }

        static Notification.Builder builder(Context context, String channel) {
            return new Notification.Builder(context, channel);
        }

        static void setTimeout(Notification.Builder builder, long duration) {
            builder.setTimeoutAfter(duration);
        }
    }

    private static final class Api28 {
        static boolean isGroupBlocked(NotificationManager manager, String id) {
            android.app.NotificationChannelGroup group = manager.getNotificationChannelGroup(id);
            return group != null && group.isBlocked();
        }
    }

    private static final class Api36 {
        private static final String PROMOTION = "android.requestPromotedOngoing";

        static boolean canPromote(Context context, NotificationManager manager) {
            return context.checkSelfPermission("android.permission.POST_PROMOTED_NOTIFICATIONS")
                    == PackageManager.PERMISSION_GRANTED && manager.canPostPromotedNotifications();
        }

        static void applyPromotion(Notification.Builder builder, Bundle extras, Long progress, Long eta) {
            extras.putBoolean(PROMOTION, true);
            if (progress != null) {
                builder.setStyle(new Notification.ProgressStyle().setProgress(progress.intValue()));
            }
            if (eta != null && eta > System.currentTimeMillis()) {
                builder.setWhen(eta).setShowWhen(true).setUsesChronometer(true).setChronometerCountDown(true);
            }
        }

        static boolean isPromotable(Notification notification) {
            return notification.hasPromotableCharacteristics();
        }

        static void clearPromotion(Notification.Builder builder, Bundle extras) {
            extras.remove(PROMOTION);
            builder.setShowWhen(false).setUsesChronometer(false);
        }
    }
}
