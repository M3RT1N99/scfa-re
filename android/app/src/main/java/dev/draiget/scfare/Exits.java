package dev.draiget.scfare;

import android.app.ActivityManager;
import android.app.ActivityManager.RunningAppProcessInfo;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;

import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * How the app's last runs ended, for Share log's zip (Logs). When Android or the player ends the game, its log just
 * stops and nothing in it says why; Android remembers how an app's last processes ended, over updates of the app too.
 */
final class Exits {
    private static final String HEADER = """
        How the app's last runs ended, as Android remembers it, the newest first. Times are the phone's.
        A log belongs to the run that started before the file's time in this zip and ended after it. If there is none,
        the game was still running, or the phone went off.
        A run without a "game" line was the setup page or Share log alone, or a build that didn't note it yet.
        A process listed twice crashed first and was closed later.
        """;
    private static final String TIME = "yyyy-MM-dd HH:mm:ss"; // as in scfa_diag.log
    /** The note's end for a process that KeepRunning ended for the player. */
    private static final String SWIPED_AWAY = ", swiped away";

    /** What Android keeps with this process, first set on the engine's thread. */
    private static volatile String sNote = "";

    private Exits() {}

    /**
     * As the engine starts: Android keeps the build and the time with this process, for its lines here. The setup page
     * and Share log leave an end behind too, which says nothing about the game.
     */
    static void noteGame(Context context) {
        String version;
        try {
            version = context.getPackageManager().getPackageInfo(context.getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e);
        }
        note(context, "game " + version + ", started " + format(TIME, System.currentTimeMillis()));
    }

    /** Just before KeepRunning ends the process of an app the player swiped away: for Android that is a kill like any. */
    static void noteSwipedAway(Context context) {
        note(context, sNote + SWIPED_AWAY);
    }

    private static void note(Context context, String note) {
        sNote = note;
        context.getSystemService(ActivityManager.class).setProcessStateSummary(note.getBytes(StandardCharsets.UTF_8));
    }

    /**
     * Adds exits.txt to `zip`, and beside it the stacks Android took of runs that crashed or stopped responding. Returns
     * how many ends Android remembers.
     */
    static int addTo(ZipOutputStream zip, Context context) throws IOException {
        List<ApplicationExitInfo> exits = context.getSystemService(ActivityManager.class)
            .getHistoricalProcessExitReasons(context.getPackageName(), 0, 0);
        StringBuilder text = new StringBuilder(HEADER);
        if (exits.isEmpty()) {
            text.append("\nNone yet.\n");
        }
        for (ApplicationExitInfo exit : exits) {
            byte[] summary = exit.getProcessStateSummary();
            String note = summary != null ? new String(summary, StandardCharsets.UTF_8) : "";
            String game = note.replace(SWIPED_AWAY, "");
            text.append('\n').append(format(TIME, exit.getTimestamp())).append("  ")
                .append(game.equals(note) ? reason(exit) : "swiped away, on the user's request").append('\n');
            if (!game.isEmpty()) {
                line(text, game);
            }
            boolean onScreen = exit.getImportance() <= RunningAppProcessInfo.IMPORTANCE_VISIBLE;
            long memory = exit.getRss(); // in kB, 0 when Android hadn't measured it yet
            line(text, "process " + exit.getPid() + (onScreen ? ", on screen, " : ", not on screen, ")
                + (memory != 0 ? memory / 1024 + " MB in memory (RSS) when last measured" : "memory not measured"));
            String description = exit.getDescription();
            if (description != null && !description.isEmpty()) {
                line(text, "Android: " + description);
            }
            byte[] trace = null;
            try {
                trace = trace(exit);
            } catch (IOException e) {
                line(text, "trace: can't be read, " + e);
            }
            if (trace != null) {
                String name = (exit.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE ? "crash_" : "trace_")
                    + format("yyyyMMdd-HHmmss", exit.getTimestamp()) + ".txt";
                line(text, "trace: " + name);
                put(zip, name, trace);
            }
        }
        put(zip, "exits.txt", text.toString().getBytes(StandardCharsets.UTF_8));
        return exits.size();
    }

    private static String reason(ApplicationExitInfo exit) {
        int status = exit.getStatus();
        return switch (exit.getReason()) {
            case ApplicationExitInfo.REASON_EXIT_SELF -> "ended itself with exit code " + status
                + (status == 0 ? ", as when it's left through its menu" : "");
            // The engine writes its own crash report and passes the signal on to Android (DiagnosticsPosix.cpp), which
            // then has its record of the crash. Where the signal alone ended the process there is none.
            case ApplicationExitInfo.REASON_SIGNALED, ApplicationExitInfo.REASON_CRASH_NATIVE -> signal(status);
            case ApplicationExitInfo.REASON_CRASH -> "crashed: an exception in the app's Java code";
            case ApplicationExitInfo.REASON_ANR -> "stopped responding (ANR)";
            case ApplicationExitInfo.REASON_LOW_MEMORY -> "killed by Android: the phone ran low on memory";
            case ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE -> "killed by Android: it used too many resources";
            case ApplicationExitInfo.REASON_FREEZER -> "killed by Android: it was frozen in the background";
            // Android 13 counts an update among these.
            case ApplicationExitInfo.REASON_USER_REQUESTED -> "swiped away or force-stopped, on the user's request"
                + (Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE ? ", or replaced by an update" : "");
            case ApplicationExitInfo.REASON_PACKAGE_UPDATED -> "replaced by an update";
            case ApplicationExitInfo.REASON_PACKAGE_STATE_CHANGE -> "ended by Android: the app was disabled or changed";
            case ApplicationExitInfo.REASON_PERMISSION_CHANGE -> "ended by Android: a permission of the app changed";
            case ApplicationExitInfo.REASON_USER_STOPPED -> "ended by Android: the phone's user was logged out";
            case ApplicationExitInfo.REASON_DEPENDENCY_DIED -> "ended by Android: a process it needed had died";
            case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> "failed to start";
            case ApplicationExitInfo.REASON_OTHER -> "ended by Android for another reason";
            case ApplicationExitInfo.REASON_UNKNOWN -> "ended, Android doesn't know why";
            default -> "ended for a reason this app doesn't know (Android's " + exit.getReason() + ")";
        };
    }

    /** An end by a signal, by Linux's numbers, the same on every processor Android runs on. */
    private static String signal(int signal) {
        String crash = switch (signal) {
            case 4 -> "SIGILL";
            case 5 -> "SIGTRAP";
            case 6 -> "SIGABRT";
            case 7 -> "SIGBUS";
            case 8 -> "SIGFPE";
            case 11 -> "SIGSEGV";
            case 31 -> "SIGSYS";
            default -> null;
        };
        if (crash != null) {
            return "crashed: signal " + signal + " (" + crash + ")";
        }
        if (signal == 9) {
            return "killed: signal 9 (SIGKILL)" + (ActivityManager.isLowMemoryKillReportSupported() ? ""
                : ", perhaps for lack of memory, which this phone doesn't report");
        }
        return "ended by signal " + signal;
    }

    /**
     * The stacks of all threads, which Android writes down when an app crashes or stops responding: the only word on
     * where the game hung, also when it ended later for another reason. Null when there are none.
     */
    private static byte[] trace(ApplicationExitInfo exit) throws IOException {
        try (InputStream in = exit.getTraceInputStream()) {
            if (in == null) {
                return null;
            }
            byte[] trace = in.readAllBytes();
            return exit.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE
                ? Tombstone.read(trace).getBytes(StandardCharsets.UTF_8) : trace;
        }
    }

    private static void line(StringBuilder text, String line) {
        text.append("    ").append(line).append('\n');
    }

    private static void put(ZipOutputStream zip, String name, byte[] content) throws IOException {
        zip.putNextEntry(new ZipEntry(name));
        zip.write(content);
        zip.closeEntry();
    }

    private static String format(String pattern, long time) {
        return new SimpleDateFormat(pattern, Locale.ROOT).format(new Date(time));
    }
}
