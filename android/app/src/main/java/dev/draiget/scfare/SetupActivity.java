package dev.draiget.scfare;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.InputType;
import android.text.format.Formatter;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;
import java.net.ConnectException;
import java.net.NoRouteToHostException;
import java.net.SocketTimeoutException;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;

/**
 * The app's first page. On the first start it asks for the game files: Forged Alliance's, copied onto the phone from
 * its folder or unpacked from a zip, rar or 7z of it, and FAF's game files, downloaded from FAF (GameFiles, FafFiles);
 * or both from a computer on the same network that shares them (PcShare), chosen here or by the link its QR code opens.
 * Every start after that goes on into the game at once. The app icon's menu brings the page back (GameFilesActivity) to
 * import files again, as what a copy lacks only shows in the game.
 */
public class SetupActivity extends Activity {
    /** The action of an intent that asks for the page although the game files are there (GameFilesActivity). */
    static final String ACTION_GAME_FILES = "dev.draiget.scfare.GAME_FILES";

    /** The pickers' answers: Forged Alliance's folder, or an archive of it. */
    private static final int CHOSE_FOLDER = 0;
    private static final int CHOSE_ARCHIVE = 1;

    private final AtomicBoolean cancelled = new AtomicBoolean();
    private boolean busy;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        GameFiles.finishImports(this);
        boolean again = ready();
        if (again && !asksForPage(getIntent())) {
            play();
            return;
        }
        setContentView(R.layout.setup);
        clearOfSystemBars();
        findViewById(R.id.again).setVisibility(again ? View.VISIBLE : View.GONE);
        button(GameFiles.Kind.FA).setOnClickListener(
            view -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), CHOSE_FOLDER));
        // Any file: phones name archives' types in many ways, and libscfa_import says what it can't read.
        findViewById(R.id.fa_archive).setOnClickListener(view -> startActivityForResult(
            new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), CHOSE_ARCHIVE));
        button(GameFiles.Kind.FAF).setOnClickListener(view -> download());
        findViewById(R.id.pc_choose).setOnClickListener(view -> askComputer());
        for (GameFiles.Kind kind : GameFiles.Kind.values()) {
            boolean ready = GameFiles.ready(this, kind);
            say(kind, getText(ready ? R.string.ready : hint(kind)), ready ? R.color.good : R.color.muted);
        }
        findViewById(R.id.play).setOnClickListener(view -> {
            view.setEnabled(false); // once: a second tap would start the game again
            play();
        });
        update();
        offerLink(getIntent());
        if (PcShare.Unfinished.get(this) != null) {
            askComputer(); // whether to go on with it
        }
    }

    /**
     * Whether `intent` asks for this page. From the recent apps, after the game has ended, Android starts the app with
     * the intent its task began with once more: that start goes into the game.
     */
    private static boolean asksForPage(Intent intent) {
        return ACTION_GAME_FILES.equals(intent.getAction())
            && (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) == 0;
    }

    /** A link from a computer's page while the page is open (the activity is singleTask). */
    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        if (findViewById(R.id.pc_choose) != null) {
            offerLink(intent);
        }
    }

    /**
     * Android draws the page under the status bar, the navigation bar and a cut-out: the bar's colour runs under them,
     * as the launcher's bar fills the top of the screen, and the bar's and the page's contents keep clear of them.
     */
    private void clearOfSystemBars() {
        View bar = findViewById(R.id.bar);
        View page = findViewById(R.id.page);
        findViewById(android.R.id.content).setOnApplyWindowInsetsListener((view, insets) -> {
            Insets clear = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            bar.setPadding(clear.left, clear.top, clear.right, 0);
            page.setPadding(clear.left, 0, clear.right, clear.bottom);
            return WindowInsets.CONSUMED;
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        Uri chosen = data != null ? data.getData() : null;
        // A second picker opened by a quick second tap answers while the first one's copy runs.
        if (busy || resultCode != RESULT_OK || chosen == null) {
            return;
        }
        if (requestCode == CHOSE_ARCHIVE) {
            run(GameFiles.Kind.FA, R.string.unpacking, R.string.unpack_failed,
                progress -> GameFiles.unpack(this, chosen, progress, cancelled), null);
        } else {
            run(GameFiles.Kind.FA, R.string.copying, R.string.copy_failed,
                progress -> GameFiles.copy(this, chosen, progress, cancelled), null);
        }
    }

    /** FAF's newest game files, from FAF's servers. */
    private void download() {
        run(GameFiles.Kind.FAF, R.string.downloading, R.string.download_failed, progress -> fromFaf(null, progress),
            null);
    }

    /** FAF's newest game files, each package from the computer's share `pc` when it has FAF's (null: none). */
    private GameFiles.Result fromFaf(PcShare.Offer pc, GameFiles.Progress progress) {
        String version;
        try {
            version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            throw new IllegalStateException(e);
        }
        FafFiles faf = new FafFiles(version, cancelled);
        try {
            return faf.download(this, faf.newest(), pc, progress);
        } catch (PcShare.Cancelled e) {
            return GameFiles.Result.of(GameFiles.Result.Status.CANCELLED);
        } catch (IOException e) {
            return GameFiles.Result.failed(String.valueOf(e.getMessage()));
        }
    }

    /**
     * Asks which computer to take the files from: the ones that share on this network, as they announce themselves,
     * or an address entered by hand; and the PIN the computer's screen shows. With a transfer that didn't end, its
     * computer is filled in: one tap goes on with it.
     */
    private void askComputer() {
        if (busy) {
            return;
        }
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(8), dp(24), 0);
        TextView looking = new TextView(this);
        looking.setText(R.string.share_looking);
        looking.setTextColor(getColor(R.color.muted));
        box.addView(looking);
        LinearLayout found = new LinearLayout(this);
        found.setOrientation(LinearLayout.VERTICAL);
        box.addView(found);
        EditText address = new EditText(this);
        address.setHint(R.string.share_address);
        address.setSingleLine();
        address.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI);
        box.addView(address);
        EditText pin = new EditText(this);
        pin.setHint(R.string.share_pin);
        pin.setSingleLine();
        pin.setInputType(InputType.TYPE_CLASS_NUMBER);
        pin.setFilters(new InputFilter[] {new InputFilter.LengthFilter(6)});
        box.addView(pin);
        PcShare.Unfinished unfinished = PcShare.Unfinished.get(this);
        if (unfinished != null) {
            address.setText(unfinished.host + ":" + unfinished.port);
            pin.setText(unfinished.pin);
        }
        TextView problem = new TextView(this);
        problem.setTextColor(getColor(R.color.bad));
        problem.setVisibility(View.GONE);
        box.addView(problem);

        AlertDialog dialog = new AlertDialog.Builder(this)
            .setTitle(R.string.share_title)
            .setView(box)
            .setPositiveButton(R.string.share_take, null)
            .setNegativeButton(android.R.string.cancel, (shown, button) -> PcShare.Unfinished.forget(this))
            .create();
        PcShare.Finder finder = new PcShare.Finder(this, pcs -> runOnUiThread(() -> list(found, pcs, address, pin)));
        dialog.setOnDismissListener(shown -> finder.close());
        dialog.setOnShowListener(shown -> dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(view -> {
            String where = address.getText().toString().trim();
            int colon = where.lastIndexOf(':');
            String host = colon >= 0 ? where.substring(0, colon) : where;
            int port = colon >= 0 ? PcShare.parsePort(where.substring(colon + 1)) : PcShare.PORT;
            String code = pin.getText().toString();
            if (host.isEmpty() || port <= 0 || host.contains("/")) {
                problem.setText(R.string.share_bad_address);
                problem.setVisibility(View.VISIBLE);
            } else if (code.length() != 6) {
                problem.setText(R.string.share_bad_pin);
                problem.setVisibility(View.VISIBLE);
            } else {
                dialog.dismiss();
                receive(host, port, code);
            }
        }));
        dialog.show();
    }

    /** The computers found, a button each that fills in its address; the PIN is still the player's to enter. */
    private void list(LinearLayout found, List<PcShare.Pc> pcs, EditText address, EditText pin) {
        found.removeAllViews();
        for (PcShare.Pc pc : pcs) {
            Button button = new Button(this);
            button.setAllCaps(false);
            button.setText(getString(R.string.share_found, pc.name, pc.host));
            button.setOnClickListener(view -> {
                address.setText(pc.host + ":" + pc.port);
                pin.requestFocus();
            });
            found.addView(button);
        }
    }

    /**
     * A link from a computer's share (scfare://share: its QR code's address leads here): takes the game files that
     * aren't on the phone yet at once, and only from an address on a local network. With all of them there it does
     * nothing, so a link can't replace files the phone has: that takes From computer on this page (receive).
     */
    private void offerLink(Intent intent) {
        Uri link = intent != null && Intent.ACTION_VIEW.equals(intent.getAction()) ? intent.getData() : null;
        PcShare.Pc pc = PcShare.fromLink(link);
        if (pc == null || busy) {
            return;
        }
        setIntent(new Intent()); // once: not again when the page is made anew
        if (!PcShare.isLocal(pc.host)) {
            new AlertDialog.Builder(this)
                .setTitle(R.string.share_title)
                .setMessage(getString(R.string.share_not_local, pc.host))
                .setPositiveButton(android.R.string.ok, null)
                .show();
            return;
        }
        if (ready()) {
            Toast.makeText(this, R.string.share_have_all, Toast.LENGTH_LONG).show();
            return;
        }
        String pin = link.getQueryParameter("pin");
        receive(pc.host, pc.port, pin != null ? pin : "");
    }

    /**
     * Both kinds of game files from a computer's share, Forged Alliance's, then FAF's (FafFiles takes each package from
     * the computer that has FAF's newest): the kind that isn't on the phone yet, or both again when both are.
     */
    private void receive(String host, int port, String pin) {
        if (busy) {
            return;
        }
        boolean again = ready();
        boolean fa = again || !GameFiles.ready(this, GameFiles.Kind.FA);
        boolean faf = again || !GameFiles.ready(this, GameFiles.Kind.FAF);
        AtomicReference<PcShare.Offer> offer = new AtomicReference<>();
        Job fafJob = progress -> fromFaf(offer.get(), progress);
        Job first = progress -> {
            try {
                offer.set(PcShare.prepare(host, port, pin));
                PcShare.Unfinished.keep(this, host, port, pin);
            } catch (PcShare.WrongPin e) {
                PcShare.Unfinished.forget(this);
                return GameFiles.Result.failed(getString(R.string.wrong_pin));
            } catch (ConnectException | NoRouteToHostException | SocketTimeoutException e) {
                return GameFiles.Result.failed(getString(R.string.no_answer, host + ":" + port));
            } catch (IOException e) {
                return GameFiles.Result.failed(String.valueOf(e.getMessage()));
            }
            return fa ? GameFiles.receive(this, offer.get(), progress, cancelled) : fafJob.run(progress);
        };
        if (fa) {
            run(GameFiles.Kind.FA, R.string.receiving, R.string.receive_failed, first,
                faf ? () -> run(GameFiles.Kind.FAF, R.string.downloading, R.string.download_failed, fafJob, null)
                    : null);
        } else {
            run(GameFiles.Kind.FAF, R.string.downloading, R.string.download_failed, first, null);
        }
    }

    private int dp(int units) {
        return Math.round(units * getResources().getDisplayMetrics().density);
    }

    private interface Job {
        GameFiles.Result run(GameFiles.Progress progress);
    }

    /**
     * Runs `job` on a thread of its own, its progress in `kind`'s row; `failed` says why it failed, `then` (or null)
     * runs once it went well.
     */
    private void run(GameFiles.Kind kind, int working, int failed, Job job, Runnable then) {
        ProgressBar bar = progress(kind);
        TextView status = status(kind);
        busy = true;
        cancelled.set(false);
        bar.setIndeterminate(true); // until the job knows how much there is
        bar.setVisibility(ProgressBar.VISIBLE);
        say(kind, getString(working, 0), R.color.muted);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        KeepRunning.need(this, KeepRunning.Need.WORK);
        update();

        new Thread(() -> {
            long[] shown = {0};
            GameFiles.Progress progress = (bytes, total) -> {
                long now = SystemClock.uptimeMillis();
                if (total > 0 && (now - shown[0] >= 200 || bytes == total)) {
                    shown[0] = now;
                    int permille = (int) Math.min(1000, bytes * 1000 / total);
                    runOnUiThread(() -> {
                        bar.setIndeterminate(false);
                        bar.setProgress(permille);
                        status.setText(getString(working, permille / 10));
                    });
                }
            };
            GameFiles.Result result;
            synchronized (GameFiles.IMPORT) {
                result = job.run(progress);
            }
            runOnUiThread(() -> done(kind, failed, result, then));
        }, "setup " + kind).start();
    }

    private void done(GameFiles.Kind kind, int failed, GameFiles.Result result, Runnable then) {
        if (isFinishing() || isDestroyed()) {
            return; // stopped with the page (stopImport), and no other import after this one either
        }
        busy = false;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        KeepRunning.need(this, KeepRunning.Need.NOTHING);
        progress(kind).setVisibility(ProgressBar.INVISIBLE);
        switch (result.status) {
            case OK -> say(kind, getText(R.string.ready), R.color.good);
            case NOT_GAME_FOLDER -> say(kind, getText(R.string.not_fa), R.color.bad);
            case ENCRYPTED -> say(kind, getText(R.string.encrypted), R.color.bad);
            case NO_ROOM -> say(kind, getString(R.string.no_room, Formatter.formatShortFileSize(this, result.bytes)),
                R.color.bad);
            case FAILED -> say(kind, getString(failed, result.reason), R.color.bad);
            case CANCELLED -> say(kind, getText(hint(kind)), R.color.muted);
        }
        update();
        if (result.status == GameFiles.Result.Status.OK) {
            if (then != null) {
                then.run();
            } else if (ready()) {
                PcShare.Unfinished.forget(this); // a folder or an archive alone leaves the computer's part to go on with
            }
        }
    }

    /** `kind`'s row says `text`, in the launcher's colour for how it stands (ready, a problem, or neither). */
    private void say(GameFiles.Kind kind, CharSequence text, int color) {
        TextView status = status(kind);
        status.setText(text);
        status.setTextColor(getColor(color));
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
        if (isFinishing()) {
            stopImport(); // before another page looks which files are there: onDestroy may lag
        }
    }

    @Override
    protected void onDestroy() {
        stopImport();
        super.onDestroy();
    }

    /**
     * The page is gone for good, and its import with it: a copy or download goes on from where it was the next time.
     * KeepRunning hears of it here, not when the import's thread is done: another page's import may be under way then.
     */
    private void stopImport() {
        if (busy) {
            busy = false;
            cancelled.set(true);
            KeepRunning.need(this, KeepRunning.Need.NOTHING);
        }
    }

    private void update() {
        for (GameFiles.Kind kind : GameFiles.Kind.values()) {
            button(kind).setEnabled(!busy);
        }
        findViewById(R.id.fa_archive).setEnabled(!busy);
        findViewById(R.id.pc_choose).setEnabled(!busy);
        findViewById(R.id.play).setEnabled(!busy && ready());
    }

    /** Both kinds of game files are on the phone. */
    private boolean ready() {
        return GameFiles.ready(this, GameFiles.Kind.FA) && GameFiles.ready(this, GameFiles.Kind.FAF);
    }

    /** Into the game: the engine's own files in place first, then the game's activity in this task. */
    private void play() {
        new Thread(() -> {
            try {
                GameFiles.prepareEngine(this);
            } catch (IOException | PackageManager.NameNotFoundException e) {
                throw new IllegalStateException("the engine's files couldn't be put in place", e);
            }
            runOnUiThread(() -> {
                startActivity(new Intent(this, GameActivity.class));
                finish();
            });
            GameFiles.deleteParts(this);
        }, "engine files").start();
    }

    private int hint(GameFiles.Kind kind) {
        return kind == GameFiles.Kind.FA ? R.string.fa_hint : R.string.faf_hint;
    }

    private Button button(GameFiles.Kind kind) {
        return findViewById(kind == GameFiles.Kind.FA ? R.id.fa_choose : R.id.faf_download);
    }

    private TextView status(GameFiles.Kind kind) {
        return findViewById(kind == GameFiles.Kind.FA ? R.id.fa_status : R.id.faf_status);
    }

    private ProgressBar progress(GameFiles.Kind kind) {
        return findViewById(kind == GameFiles.Kind.FA ? R.id.fa_progress : R.id.faf_progress);
    }
}
