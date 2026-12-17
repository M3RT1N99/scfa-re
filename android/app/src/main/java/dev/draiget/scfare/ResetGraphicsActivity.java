package dev.draiget.scfare;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Bundle;
import android.widget.Toast;

/**
 * Reset graphics from the app icon's menu (res/xml/shortcuts.xml), for graphics settings that leave no picture to change
 * them in: the game puts them back to what suits this device as the player comes to it (the engine's optionslogic.lua).
 * One that runs does it at once and goes on, else its start does (/resetgraphics). In a task of its own for the same
 * reason as ShareLogsActivity.
 */
public class ResetGraphicsActivity extends Activity {
    private static final String ASKED = "reset_graphics";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
            .setTitle(R.string.reset_graphics)
            .setMessage(R.string.reset_graphics_text)
            .setPositiveButton(R.string.reset_graphics_yes, (dialog, which) -> {
                start(this).edit().putBoolean(ASKED, true).apply();
                startActivity(getPackageManager().getLaunchIntentForPackage(getPackageName()));
            })
            .setNegativeButton(android.R.string.cancel, null)
            .setOnDismissListener(dialog -> finish())
            .show();
    }

    /** Whether the player asked for it since the game did it last. It does it now, and the player is told. */
    static boolean takeRequest(Context context) {
        SharedPreferences start = start(context);
        boolean asked = start.getBoolean(ASKED, false);
        if (asked) {
            start.edit().remove(ASKED).apply();
            // From the engine's thread; the page that says it belongs to the main one.
            context.getMainExecutor().execute(
                () -> Toast.makeText(context, R.string.reset_graphics_done, Toast.LENGTH_LONG).show());
        }
        return asked;
    }

    private static SharedPreferences start(Context context) {
        return context.getSharedPreferences("start", Context.MODE_PRIVATE);
    }
}
