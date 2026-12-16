package dev.draiget.scfare;

import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.Process;
import android.os.SystemClock;
import android.util.Log;

/**
 * Keeps what the player left behind. Android cuts the network of an app that isn't on the screen within seconds, and
 * ends its process when it wants the memory, unless a service like this one runs: it starts as the player leaves the app
 * with something under way (Need), and ends when they are back, when nothing is under way any more, or when they stayed
 * away too long. All of it runs on the app's main thread.
 */
public final class KeepRunning extends Service {
    /** What is under way, in the engine's order (src/platform/Background.h), which gives its number. */
    enum Need {
        NOTHING(0, 0),
        /** Nothing yet: the engine starts, or what the player asked for last may begin. The engine ends it in seconds. */
        MOMENT(0, 1),
        /** A game played alone: it waits for the player. */
        KEPT(R.string.kept, 120),
        /** Loading, a download, the setup page's copy: until it is done. The limit is for one that never is. */
        WORK(R.string.working, 180),
        /** A game with others, who wait for this phone, or an answer the launcher waits for. */
        NETWORK(R.string.connected, 30);

        final int text;
        /** How long it is kept without the player. */
        final long limitMs;

        Need(int text, int minutes) {
            this.text = text;
            limitMs = minutes * 60_000L;
        }

        /** Whether the phone has to stay awake for it once the screen is off. */
        boolean awake() {
            return this != NOTHING && this != KEPT;
        }
    }

    private static final String TAG = "scfa-re";
    private static final String CHANNEL = "background";
    private static final int NOTIFICATION = 1;
    private static final long CHECK_MS = 30_000;

    private static Need sNeed = Need.NOTHING;
    /** When the player left the app (elapsedRealtime), 0 while they are in it; and the page they left it from. */
    private static long sLeftAt;
    private static Class<? extends Activity> sPage;
    /** The player stayed away longer than the need's limit: nothing is kept until they are back. */
    private static boolean sGivenUp;
    /** Android was asked for the service, which comes a moment later and must not be stopped before. */
    private static boolean sStarted;
    private static KeepRunning sService;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable check = this::check;
    private PowerManager.WakeLock wakeLock;

    /** What is under way now. */
    static void need(Context context, Need need) {
        sNeed = need;
        follow(context);
    }

    /** The player is in the app: a page's onResume. */
    static void entered(Context context) {
        sLeftAt = 0;
        sGivenUp = false;
        follow(context);
    }

    /** The player leaves `page`: its onPause, as Android starts no service for an app that isn't on the screen. */
    static void left(Activity page) {
        if (page.isFinishing()) {
            return; // the page ended, with what it did
        }
        sLeftAt = SystemClock.elapsedRealtime();
        sPage = page.getClass();
        follow(page);
    }

    private static boolean wanted() {
        return sLeftAt != 0 && !sGivenUp && sNeed != Need.NOTHING;
    }

    private static void follow(Context context) {
        if (sService != null) {
            sService.update();
        } else if (wanted() && !sStarted) {
            Context app = context.getApplicationContext();
            try {
                app.startForegroundService(new Intent(app, KeepRunning.class));
                sStarted = true;
            } catch (IllegalStateException e) {
                refused(e);
            }
        }
    }

    /** Android said no: the app is like any other in the background then. */
    private static void refused(IllegalStateException reason) {
        Log.w(TAG, "nothing is kept running in the background", reason);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        sService = this;
        try {
            // Even when it isn't wanted any more: Android ends an app whose service is stopped before this.
            startForeground(NOTIFICATION, notification());
        } catch (IllegalStateException e) {
            refused(e);
            sGivenUp = true;
        }
        update();
        return START_NOT_STICKY;
    }

    /** Follows what is wanted now, or ends. */
    private void update() {
        handler.removeCallbacks(check);
        if (!wanted()) {
            stopSelf();
            return;
        }
        getSystemService(NotificationManager.class).notify(NOTIFICATION, notification());
        if (!sNeed.awake()) {
            letSleep();
        } else {
            if (wakeLock == null) {
                wakeLock = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "scfa-re:background");
                wakeLock.setReferenceCounted(false);
            }
            wakeLock.acquire(sNeed.limitMs);
        }
        handler.postDelayed(check, CHECK_MS);
    }

    private void check() {
        if (SystemClock.elapsedRealtime() - sLeftAt < sNeed.limitMs) {
            handler.postDelayed(check, CHECK_MS);
        } else {
            sGivenUp = true;
            update();
        }
    }

    private void letSleep() {
        if (wakeLock != null) {
            wakeLock.release();
        }
    }

    private Notification notification() {
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel(CHANNEL, getString(R.string.background), NotificationManager.IMPORTANCE_LOW));
        Notification.Builder notification = new Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.notification)
            .setContentTitle(getString(R.string.brand))
            .setOngoing(true);
        if (sNeed.text != 0) {
            notification.setContentText(getString(sNeed.text));
        }
        if (sPage != null) {
            // The page that is there, not a second one over it.
            Intent back = new Intent(this, sPage).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            notification.setContentIntent(PendingIntent.getActivity(this, 0, back,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        }
        return notification.build();
    }

    /**
     * The player swiped the app away: it ends, as it does without this service, for whose sake Android would leave it
     * running. The service goes first, as Android starts one anew that ended with its app.
     */
    @Override
    public void onTaskRemoved(Intent rootIntent) {
        stopSelf();
        Exits.noteSwipedAway(this);
        Process.killProcess(Process.myPid());
    }

    @Override
    public void onDestroy() {
        handler.removeCallbacks(check);
        letSleep();
        sService = null;
        sStarted = false;
        follow(this); // the player left again while it ended
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
