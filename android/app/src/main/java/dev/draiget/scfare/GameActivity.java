package dev.draiget.scfare;

import android.app.GameManager;
import android.content.Context;
import android.os.Bundle;
import android.provider.Settings;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;

import java.util.ArrayList;
import java.util.List;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/**
 * The game: SDL's activity running the engine's client (libscfa_client.so, src/platform/posix/ClientMainPosix.cpp) on
 * the game files GameFiles put in place, as tools/release/linux/scfa-launch starts it on Linux. The client sets HOME to
 * the folder GameFiles.home names (SDL_GetAndroidExternalStoragePath, else the private one) itself.
 */
public class GameActivity extends SDLActivity {
    /** Whether the game runs: it ends with the process it was started in (onDestroy). */
    static boolean runs() {
        return mActivityCreated;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The setup page did this, but Android can bring back a game that was killed without that page.
        GameFiles.finishImports(this);
        super.onCreate(savedInstanceState);
    }

    @Override
    protected String[] getLibraries() {
        // SDL is linked into the client; its JNI_OnLoad is there.
        return new String[] {"scfa_client"};
    }

    @Override
    protected String[] getArguments() {
        // SDL asks once, as it starts the engine: the run before keeps its log, for a crash's report (Logs), and
        // Android notes that this process has the game (Exits).
        Logs.keepPrevious(this);
        Exits.noteGame(this);
        // Android's id for this app on this phone, which only Java can ask for: FAF's lobby wants it in the unique_id
        // (src/online/FafUidMachineAndroid.cpp).
        String id = Settings.Secure.getString(getContentResolver(), Settings.Secure.ANDROID_ID);
        if (id != null) {
            nativeSetenv("SCFA_ANDROID_ID", id);
        }
        // The program path first, which ClientMainPosix.cpp takes as the executable's, then the command line.
        List<String> arguments = new ArrayList<>(List.of(GameFiles.program(this).getPath(), "/init",
            GameFiles.initFile(this).getPath(), "/log", Logs.current(this).getPath()));
        if (ResetGraphicsActivity.takeRequest(this)) {
            arguments.add("/resetgraphics");
        }
        return arguments.toArray(new String[0]);
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new GameSurface(context);
    }

    /** The engine's ShareLogs (platform/Process.h, through JNI from its thread): the logs to the share sheet. */
    public boolean shareLogs() {
        Logs.share(this, null);
        return true;
    }

    /** Whether Reset graphics brought the player back to a game that runs (src/platform/Background.h, as shareLogs). */
    public boolean takeGraphicsReset() {
        return ResetGraphicsActivity.takeRequest(this);
    }

    /** What goes on once the player has left the app (src/platform/Background.h, from the engine's thread). */
    public void keepRunning(int need) {
        runOnUiThread(() -> KeepRunning.need(this, KeepRunning.Need.values()[need]));
    }

    /**
     * The engine's update (platform/Process.h InstallPackage, through JNI from its thread): the downloaded APK to the
     * system's installer (SelfUpdate). Null when it took the APK, else why not.
     */
    public String installUpdate(String path) {
        return SelfUpdate.install(this, path);
    }

    /** The touch layer's buzz (WindowSdlPosix.cpp, from the engine's thread): a hold, a rest, a group stored. */
    public void buzz() {
        runOnUiThread(() -> {
            if (mSurface != null) {
                mSurface.performHapticFeedback(HapticFeedbackConstants.LONG_PRESS);
            }
        });
    }

    /**
     * What the screen says of its size, for the touch layer's millimetre (src/platform/touch/ScreenSize.h, from the
     * engine's thread): the short side of the active display mode and of the largest in pixels, the panel's dots per
     * inch, the short side the apps see in pixels and their dots per inch. Phones that scale their panel down say the
     * largest mode's dots per inch in a smaller one, so the engine needs them all to tell.
     */
    @SuppressWarnings("deprecation") // the real metrics are the panel's numbers the engine's rule was measured on
    public float[] screenNumbers() {
        Display display = getDisplay();
        DisplayMetrics metrics = new DisplayMetrics();
        display.getRealMetrics(metrics);
        int largest = 0;
        for (Display.Mode mode : display.getSupportedModes()) {
            largest = Math.max(largest, shortSide(mode));
        }
        return new float[] {shortSide(display.getMode()), largest, (metrics.xdpi + metrics.ydpi) / 2,
            Math.min(metrics.widthPixels, metrics.heightPixels), metrics.densityDpi};
    }

    /**
     * The mode the player gave this game on the phone (platform/Power.h, from the engine's thread): GameManager's
     * GAME_MODE_... numbers.
     */
    public int gameMode() {
        return getSystemService(GameManager.class).getGameMode();
    }

    private static int shortSide(Display.Mode mode) {
        return Math.min(mode.getPhysicalWidth(), mode.getPhysicalHeight());
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        // Back is the game's Escape: it closes a dialog, goes back a page, opens the game's menu. A mouse's back
        // button stays SDL's.
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK && (event.getSource() & InputDevice.SOURCE_MOUSE) != InputDevice.SOURCE_MOUSE) {
            event = new KeyEvent(event.getDownTime(), event.getEventTime(), event.getAction(), KeyEvent.KEYCODE_ESCAPE,
                event.getRepeatCount(), event.getMetaState(), event.getDeviceId(), event.getScanCode(), event.getFlags(),
                event.getSource());
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    protected void onResume() {
        super.onResume();
        KeepRunning.entered(this);
    }

    @Override
    protected void onPause() {
        super.onPause();
        KeepRunning.left(this);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        // The engine runs once per process: after it has ended, the next start is a process of its own, not SDL's
        // second activity, which would only end the process then.
        if (mSDLMainFinished) {
            System.exit(0);
        }
    }
}
