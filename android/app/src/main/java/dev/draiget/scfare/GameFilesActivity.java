package dev.draiget.scfare;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.widget.Toast;

/**
 * Game files from the app icon's menu (res/xml/shortcuts.xml): opens the setup page although the files are there, to
 * import them again. It runs in a task of its own, as a static shortcut clears the task it starts in, which would end a
 * running game or import; a page that is open comes to the front as it is. The running game reads its files, so they
 * can't change under it: the player has to exit it first.
 */
public class GameFilesActivity extends Activity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        if (GameActivity.runs()) {
            Toast.makeText(this, R.string.game_runs, Toast.LENGTH_LONG).show();
        } else {
            startActivity(new Intent(SetupActivity.ACTION_GAME_FILES, null, this, SetupActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        }
        finish();
    }
}
