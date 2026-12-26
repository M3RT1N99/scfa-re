package dev.draiget.scfare;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Binder;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Base64;

import java.io.File;
import java.io.IOException;

/** Read-only game data and one-use replay tokens for the signed Android client. */
public final class StatusProvider extends ContentProvider {
    static final ReplayRequest.Token TOKEN = new ReplayRequest.Token();
    // SHA-256 of the signer of FAForever.Client_1.1.0_android_arm64.apk, encoded as Base64.
    // 01d2419f0b25b57c53dfaf214148f2574245690bf37a60774b7ac109b0c9d5a0
    private static final String SIGNER = "AdJBnwsltXxT368hQUjyV0JFaQvzemB3S3rBCbDJ1aA=";

    static boolean allowed(Context context, String caller) {
        if (!ReplayRequest.CLIENT.equals(caller)) {
            return false;
        }
        PackageManager packages = context.getPackageManager();
        return ReplayRequest.trusted(
            packages.hasSigningCertificate(caller, Base64.decode(SIGNER, Base64.DEFAULT), PackageManager.CERT_INPUT_SHA256),
            (context.getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0,
            packages.checkSignatures(context.getPackageName(), caller) == PackageManager.SIGNATURE_MATCH);
    }

    static String installed(Context context) {
        synchronized (GameFiles.class) {
            if (!GameFiles.ready(context, GameFiles.Kind.FAF)) {
                return "";
            }
            return ReplayRequest.version(GameFiles.readTextOrEmpty(new File(GameFiles.faf(context), "fa_path.lua")));
        }
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] args, String order) {
        if (!"/game_data".equals(uri.getPath())) {
            return null;
        }
        MatrixCursor cursor = new MatrixCursor(new String[] {"game_running", "game_versions"});
        Context context = getContext();
        if (allowed(context, getCallingPackage())) {
            long identity = Binder.clearCallingIdentity();
            try {
                cursor.addRow(new Object[] {GameActivity.runs() ? 1 : 0, installed(context)});
            } finally {
                Binder.restoreCallingIdentity(identity);
            }
        }
        return cursor;
    }

    @Override
    public Bundle call(String method, String arg, Bundle extras) {
        Context context = getContext();
        String caller = getCallingPackage();
        if (!allowed(context, caller)) {
            return null;
        }
        Bundle result = new Bundle();
        if ("play_token".equals(method)) {
            result.putString("token", TOKEN.issue(SystemClock.elapsedRealtime()));
            return result;
        }
        if (!"game_logs".equals(method)) {
            return null;
        }
        // Grant only this snapshot, as the engine, after checking the original Binder caller.
        long identity = Binder.clearCallingIdentity();
        try {
            synchronized (Logs.class) {
                File archive = Logs.forClient(context);
                if (archive == null) {
                    result.putString("message", "No game logs yet.");
                } else {
                    Uri uri = LogProvider.uri(context, archive);
                    context.grantUriPermission(caller, uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    result.putParcelable("uri", uri);
                }
            }
        } catch (IOException | SecurityException e) {
            result.putString("message", "Could not prepare the game logs.");
        } finally {
            Binder.restoreCallingIdentity(identity);
        }
        return result;
    }

    @Override public String getType(Uri uri) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues values, String where, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String where, String[] args) { throw new UnsupportedOperationException(); }
}
