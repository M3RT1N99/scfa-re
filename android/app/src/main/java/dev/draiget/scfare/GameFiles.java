package dev.draiget.scfare;

import android.content.ContentResolver;
import android.content.Context;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.os.StatFs;
import android.provider.DocumentsContract;
import android.util.Log;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * The game's files on the phone, laid out as tools/release/linux/scfa-launch lays them out on Linux. The engine finds
 * the user's folders under HOME (platform/posix/Win32Shim.cpp; FAF's data folder is ~/.faforever,
 * moho/app/LauncherPaths.h), which the game sets to the app's external files folder: Forged Alliance's files, copied
 * from the folder the player chooses, unpacked from a zip, rar or 7z of it or taken from a computer's share (PcShare),
 * go into fa/ there, FAF's, downloaded from FAF (FafFiles), into .faforever/, with a fa_path.lua naming fa/. Each
 * import fills a ".part" folder beside the one it is for, and what is there already stays as it is until the new files
 * are all in (put). The engine's own files (the scfa folder, scfa-lua.nx2), which it finds next to its executable, come
 * from the app's assets into engine/ of the app's private files, beside the program path the game names.
 */
final class GameFiles {
    /** Forged Alliance's folders the game reads (FAF's init_faf.lua mounts them from fa_path); its bin is Windows'. */
    private static final String[] FA_FOLDERS = {"gamedata", "fonts", "sounds", "movies", "maps"};
    /** The room a copy leaves free on the device. */
    private static final long ROOM_KEPT = 256L * 1024 * 1024;
    /** How far below the chosen folder Forged Alliance's is looked for, and at most how many folders are listed. */
    private static final int SEARCH_DEPTH = 3;
    private static final int SEARCH_FOLDERS = 2000;

    // How unpackArchive ended: FaUnpack::End's numbers (src/update/FaArchive.h).
    private static final int UNPACK_DONE = 0;
    private static final int UNPACK_NOT_FA = 1;
    private static final int UNPACK_ENCRYPTED = 2;
    private static final int UNPACK_NO_ROOM = 3;
    private static final int UNPACK_STOPPED = 5;

    enum Kind { FA, FAF }

    /**
     * Held while an import runs and while what one left is removed. A page that was closed takes a moment to stop its
     * import, and one started on the next page would fill the same ".part" folder meanwhile.
     */
    static final Object IMPORT = new Object();

    private static final String TAG = "scfa";

    /** How a copy ended: OK, or why not. */
    static final class Result {
        enum Status { OK, NOT_GAME_FOLDER, ENCRYPTED, NO_ROOM, FAILED, CANCELLED }

        final Status status;
        /** NO_ROOM: the bytes still needed; FAILED: the reason; ENCRYPTED: the file that needs a password. */
        final long bytes;
        final String reason;

        private Result(Status status, long bytes, String reason) {
            this.status = status;
            this.bytes = bytes;
            this.reason = reason;
        }

        static Result of(Status status) {
            return new Result(status, 0, "");
        }

        static Result noRoom(long bytes) {
            return new Result(Status.NO_ROOM, bytes, "");
        }

        static Result failed(String reason) {
            return new Result(Status.FAILED, 0, reason);
        }

        static Result encrypted(String file) {
            return new Result(Status.ENCRYPTED, 0, file);
        }
    }

    /** A copy's or a download's progress, from 0 to `total` bytes (-1: the total isn't known). */
    interface Progress {
        void copied(long bytes, long total);
    }

    private GameFiles() {}

    static File home(Context context) {
        File external = context.getExternalFilesDir(null);
        return external != null ? external : context.getFilesDir();
    }

    static File fa(Context context) {
        return new File(home(context), "fa");
    }

    static File faf(Context context) {
        return new File(home(context), ".faforever");
    }

    private static File folder(Context context, Kind kind) {
        return kind == Kind.FA ? fa(context) : faf(context);
    }

    /** The folder an import into `folder` fills. */
    static File part(File folder) {
        return new File(folder.getPath() + ".part");
    }

    /** The folder an import that is all in goes into `folder` from (put). */
    private static File whole(File folder) {
        return new File(folder.getPath() + ".whole");
    }

    /** The program path the game names: no file is there, its folder holds the engine's own files. */
    static File program(Context context) {
        return new File(new File(context.getFilesDir(), "engine"), "ForgedAlliance");
    }

    static File initFile(Context context) {
        return new File(new File(faf(context), "bin"), "init_faf.lua");
    }

    static boolean ready(Context context, Kind kind) {
        if (whole(folder(context, kind)).exists()) {
            return false; // old and new files are mixed until the last one is in place (finish)
        }
        if (kind == Kind.FA) {
            return new File(fa(context), "gamedata").isDirectory();
        }
        return initFile(context).isFile() && new File(faf(context), "fa_path.lua").isFile();
    }

    /**
     * Puts an import that is all in, `made`, into `folder`: each of its files and folders replaces the one of its name
     * there, and what it doesn't bring stays, as FAF's data folder also holds the player's replays. The import counts
     * from its rename on: if the app ends before the last file is in place, finishImports goes on with it.
     */
    static synchronized Result put(File made, File folder, AtomicBoolean cancelled) throws IOException {
        if (cancelled.get()) {
            return Result.of(Result.Status.CANCELLED);
        }
        finish(folder);
        rename(made, whole(folder));
        finish(folder);
        return Result.of(Result.Status.OK);
    }

    /**
     * Finishes the imports whose files were still going into place when the app ended. A kind whose import can't be
     * finished isn't ready, and the next import of it says why.
     */
    static synchronized void finishImports(Context context) {
        for (Kind kind : Kind.values()) {
            try {
                finish(folder(context, kind));
            } catch (IOException e) {
                Log.w(TAG, "the import of " + kind + " can't be finished", e);
            }
        }
    }

    private static void finish(File folder) throws IOException {
        File whole = whole(folder);
        File[] files = whole.listFiles();
        if (files == null) {
            return; // no import to finish
        }
        makeFolder(folder);
        for (File file : files) {
            if (file.getName().startsWith(".")) {
                continue; // the import's own note of what it was filled from
            }
            File place = new File(folder, file.getName());
            deleteTree(place);
            rename(file, place);
        }
        deleteTree(whole);
    }

    /** Removes what imports that were stopped left, once the player goes on with the files that are there. */
    static void deleteParts(Context context) {
        synchronized (IMPORT) {
            for (Kind kind : Kind.values()) {
                deleteTree(part(folder(context, kind)));
            }
        }
    }

    /**
     * The engine's own files from the assets, again whenever the app was installed or updated since. One call at a
     * time: a page made again while the first call runs starts the game too, and finds the files in place then.
     */
    static synchronized void prepareEngine(Context context) throws IOException, PackageManager.NameNotFoundException {
        File folder = program(context).getParentFile();
        long installed = context.getPackageManager().getPackageInfo(context.getPackageName(), 0).lastUpdateTime;
        File stamp = new File(folder, ".installed");
        if (stamp.isFile() && readText(stamp).equals(Long.toString(installed))) {
            return;
        }
        deleteTree(folder);
        copyAssets(context.getAssets(), "engine", folder);
        writeText(stamp, Long.toString(installed));
    }

    /**
     * Copies Forged Alliance's files from `tree`, the folder the player chose or a folder below it (findGame), into
     * place: into a ".part" folder first, which a copy that was stopped goes on from (a file there with the source's size
     * is kept), put into place when everything is in.
     */
    static Result copy(Context context, Uri tree, Progress progress, AtomicBoolean cancelled) {
        ContentResolver resolver = context.getContentResolver();
        try {
            Entry game = findGame(resolver, tree, new Entry(DocumentsContract.getTreeDocumentId(tree), "", true, 0));
            if (game == null) {
                return Result.of(Result.Status.NOT_GAME_FOLDER);
            }
            File part = partFrom(context, "folder " + tree);
            List<Entry> files = new ArrayList<>();
            List<Entry> top = children(resolver, tree, game);
            for (String name : FA_FOLDERS) {
                Entry folder = find(top, name, true);
                if (folder != null) {
                    collect(resolver, tree, folder, name, files);
                }
            }

            long total = 0;
            long needed = 0;
            for (Entry file : files) {
                total += file.size;
                needed += copied(new File(part, file.path), file) ? 0 : file.size;
            }
            long room = new StatFs(home(context).getPath()).getAvailableBytes() - ROOM_KEPT;
            if (needed > room) {
                return Result.noRoom(needed - Math.max(room, 0));
            }

            long done = 0;
            byte[] buffer = new byte[1 << 20];
            for (Entry file : files) {
                File out = new File(part, file.path);
                if (!copied(out, file)) {
                    copyFile(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, file.id), out, buffer,
                        done, total, progress, cancelled);
                }
                done += file.size;
                progress.copied(done, total);
            }
            return put(part, fa(context), cancelled);
        } catch (Cancelled e) {
            return Result.of(Result.Status.CANCELLED);
        } catch (IOException | RuntimeException e) {
            return Result.failed(String.valueOf(e.getMessage()));
        }
    }

    /**
     * Unpacks Forged Alliance's files from `archive`, a zip, rar, 7z or tar the player chose, as libscfa_import finds
     * them in it (src/update/FaArchive.h): into a ".part" folder first, which an unpacking that was stopped goes on from,
     * the game's folders put into place when everything is in.
     */
    static Result unpack(Context context, Uri archive, Progress progress, AtomicBoolean cancelled) {
        try (ParcelFileDescriptor file = context.getContentResolver().openFileDescriptor(archive, "r")) {
            if (file == null) {
                throw new IOException("can't open " + archive);
            }
            long total = file.getStatSize(); // -1 for a file that isn't on the device
            File part = partFrom(context, "archive " + archive + " " + total);
            System.loadLibrary("scfa_import");
            Unpacked unpacked = unpackArchive(file.getFd(), part.getPath(), ROOM_KEPT, read -> {
                progress.copied(total < 0 ? read : Math.min(read, total), total);
                return !cancelled.get();
            });
            switch (unpacked.end) {
                case UNPACK_DONE -> {
                    Result result = put(new File(unpacked.folder), fa(context), cancelled);
                    if (result.status == Result.Status.OK) {
                        deleteTree(part);
                    }
                    return result;
                }
                case UNPACK_NOT_FA -> {
                    deleteTree(part);
                    return Result.of(Result.Status.NOT_GAME_FOLDER);
                }
                case UNPACK_ENCRYPTED -> {
                    deleteTree(part);
                    return Result.encrypted(unpacked.reason);
                }
                case UNPACK_NO_ROOM -> {
                    return Result.noRoom(unpacked.bytes);
                }
                case UNPACK_STOPPED -> {
                    return Result.of(Result.Status.CANCELLED);
                }
                default -> {
                    return Result.failed(unpacked.reason);
                }
            }
        } catch (IOException | RuntimeException | UnsatisfiedLinkError e) {
            return Result.failed(String.valueOf(e.getMessage()));
        }
    }

    /**
     * Takes Forged Alliance's files from a computer's share (PcShare): its fa/<folder>/... files into a ".part" folder
     * first, which a transfer that was stopped goes on from (a file there with the computer's size is kept, one cut
     * short goes on from where it stopped), put into place when everything is in.
     */
    static Result receive(Context context, PcShare.Offer offer, Progress progress, AtomicBoolean cancelled) {
        try {
            List<PcShare.Shared> files = new ArrayList<>();
            boolean gamedata = false;
            for (PcShare.Shared file : offer.files) {
                String path = file.name.startsWith("fa/") ? file.name.substring(3) : null;
                if (path != null && isSafePath(path)) {
                    files.add(file);
                    gamedata |= path.startsWith("gamedata/");
                }
            }
            if (!gamedata) {
                return Result.of(Result.Status.NOT_GAME_FOLDER);
            }
            File part = partFrom(context, "computer " + offer.name);

            long total = 0;
            long needed = 0;
            for (PcShare.Shared file : files) {
                long have = new File(part, file.name.substring(3)).length();
                total += file.size;
                needed += have <= file.size ? file.size - have : file.size;
            }
            long room = new StatFs(home(context).getPath()).getAvailableBytes() - ROOM_KEPT;
            if (needed > room) {
                return Result.noRoom(needed - Math.max(room, 0));
            }

            long all = total;
            PcShare.fetch(offer, files, file -> new File(part, file.name.substring(3)),
                bytes -> progress.copied(bytes, all), cancelled);
            return put(part, fa(context), cancelled);
        } catch (PcShare.Cancelled e) {
            return Result.of(Result.Status.CANCELLED);
        } catch (IOException | RuntimeException e) {
            return Result.failed(String.valueOf(e.getMessage()));
        }
    }

    /** A path below one of the game's folders, as the share names it: no step out, no root, no backslash. */
    private static boolean isSafePath(String path) {
        if (path.isEmpty() || path.startsWith("/") || path.contains("\\") || path.contains("\0")) {
            return false;
        }
        String[] steps = path.split("/", -1);
        for (String step : steps) {
            if (step.isEmpty() || step.equals(".") || step.equals("..")) {
                return false;
            }
        }
        return steps.length > 1 && isGameFolder(steps[0]) && steps[0].equals(steps[0].toLowerCase(Locale.ROOT));
    }

    /** How libscfa_import's unpacking ended (FaUnpack, src/update/FaArchive.h); the native side makes it. */
    static final class Unpacked {
        final int end;
        /** UNPACK_DONE: the folder below the ".part" folder that holds the game's folders. */
        final String folder;
        /** UNPACK_NO_ROOM: the bytes still needed. */
        final long bytes;
        /** Why it failed, or for UNPACK_ENCRYPTED the file that needs a password. */
        final String reason;

        /** The texts come as UTF-8 bytes: a name from an archive needn't be the modified UTF-8 JNI's strings take. */
        Unpacked(int end, byte[] folder, long bytes, byte[] reason) {
            this.end = end;
            this.folder = new String(folder, StandardCharsets.UTF_8);
            this.bytes = bytes;
            this.reason = new String(reason, StandardCharsets.UTF_8);
        }
    }

    /** An unpacking's progress, which says whether it goes on. */
    interface Unpacking {
        /** The archive's bytes read so far; false stops the unpacking. */
        boolean unpacked(long read);
    }

    /**
     * Forged Alliance's folders from the archive open on `fd` into a folder below `part`, with `kept` bytes of the
     * device's room left free (src/update/FaArchiveAndroid.cpp).
     */
    private static native Unpacked unpackArchive(int fd, String part, long kept, Unpacking watch);

    /** The ".part" folder's file naming what it was filled from. */
    private static final String SOURCE = ".source";

    /**
     * Forged Alliance's ".part" folder for an import from `source`: with what a run that was stopped left there if that
     * run read `source` too, else empty.
     */
    private static File partFrom(Context context, String source) throws IOException {
        File part = part(fa(context));
        File stamp = new File(part, SOURCE);
        if (!readTextOrEmpty(stamp).equals(source)) {
            deleteTree(part);
            makeFolder(part);
            writeText(stamp, source);
        }
        return part;
    }

    /**
     * The folder of `tree` that holds Forged Alliance, `top` or one below it, as libscfa_import finds it in an archive
     * (src/update/FaArchive.h): of the folders whose gamedata holds .scd files, the one with the most, the nearest of
     * those. FAF's data folder, whose gamedata holds .nx2 files, is none of them. The game's own folders aren't looked
     * into; neither is anything deeper than SEARCH_DEPTH, nor past SEARCH_FOLDERS folders.
     */
    private static Entry findGame(ContentResolver resolver, Uri tree, Entry top) throws IOException {
        Entry best = null;
        int bestData = 0;
        int listed = 0;
        List<Entry> level = Collections.singletonList(top);
        for (int depth = 0; depth <= SEARCH_DEPTH && !level.isEmpty(); depth++) {
            List<Entry> below = new ArrayList<>();
            for (Entry folder : level) {
                if (++listed > SEARCH_FOLDERS) {
                    return best;
                }
                List<Entry> children = children(resolver, tree, folder);
                Entry gamedata = find(children, "gamedata", true);
                int data = gamedata != null ? gameData(children(resolver, tree, gamedata)) : 0;
                if (data > bestData) {
                    best = folder;
                    bestData = data;
                }
                for (Entry child : children) {
                    if (child.folder && !isGameFolder(child.name)) {
                        below.add(child);
                    }
                }
            }
            level = below;
        }
        return best;
    }

    /** The .scd files among a gamedata folder's `entries`. */
    private static int gameData(List<Entry> entries) {
        int count = 0;
        for (Entry entry : entries) {
            if (!entry.folder && entry.name.toLowerCase(Locale.ROOT).endsWith(".scd")) {
                count++;
            }
        }
        return count;
    }

    private static boolean isGameFolder(String name) {
        for (String folder : FA_FOLDERS) {
            if (folder.equalsIgnoreCase(name)) {
                return true;
            }
        }
        return false;
    }

    /**
     * fa_path.lua, which FAF's init file reads, as scfa-re-setup writes it (tools/cmd/scfa-re-setup/gamefiles.go): the
     * phone's copy of Forged Alliance, and the featured mod and version of FAF's files. The game's default vault is the
     * player's Documents folder.
     */
    static void writeFaPath(File file, File fa, int version, String client) throws IOException {
        writeText(file, "fa_path = " + luaQuote(fa.getPath()) + "\nGameType = \"faf\"\nGameVersion = \"" + version
            + "\"\nClientVersion = " + luaQuote(client) + "\n");
    }

    private static String luaQuote(String text) {
        return "\"" + text.replace("\\", "\\\\").replace("\"", "\\\"") + "\"";
    }

    /** One document of the chosen tree, with its path under the target. */
    private static final class Entry {
        final String id;
        final String name;
        final boolean folder;
        final long size;
        String path;

        Entry(String id, String name, boolean folder, long size) {
            this.id = id;
            this.name = name;
            this.folder = folder;
            this.size = size;
            this.path = name;
        }

        Entry at(String path) {
            this.path = path;
            return this;
        }
    }

    private static final class Cancelled extends IOException {
        Cancelled() {
            super("cancelled");
        }
    }

    private static List<Entry> children(ContentResolver resolver, Uri tree, Entry folder) throws IOException {
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder.id);
        String[] columns = {
            DocumentsContract.Document.COLUMN_DOCUMENT_ID,
            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
            DocumentsContract.Document.COLUMN_MIME_TYPE,
            DocumentsContract.Document.COLUMN_SIZE,
        };
        List<Entry> entries = new ArrayList<>();
        try (Cursor cursor = resolver.query(uri, columns, null, null, null)) {
            if (cursor == null) {
                throw new IOException("can't list " + folder.path);
            }
            while (cursor.moveToNext()) {
                boolean isFolder = DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2));
                entries.add(new Entry(cursor.getString(0), cursor.getString(1), isFolder, cursor.isNull(3) ? 0 : cursor.getLong(3)));
            }
        }
        return entries;
    }

    /** Whether an earlier copy that was stopped got `file` in already. */
    private static boolean copied(File out, Entry file) {
        return out.isFile() && out.length() == file.size;
    }

    /** The entry named `name` in any case (Windows' names), a folder or a file as asked. */
    private static Entry find(List<Entry> entries, String name, boolean folder) {
        for (Entry entry : entries) {
            if (entry.folder == folder && entry.name.equalsIgnoreCase(name)) {
                return entry;
            }
        }
        return null;
    }

    /** The files below `folder`, at any depth, under `path` (the folder's name in lower case). */
    private static void collect(ContentResolver resolver, Uri tree, Entry folder, String path, List<Entry> files) throws IOException {
        for (Entry entry : children(resolver, tree, folder)) {
            String below = path + "/" + entry.name;
            if (entry.folder) {
                collect(resolver, tree, entry, below, files);
            } else {
                files.add(entry.at(below));
            }
        }
    }

    private static void copyFile(ContentResolver resolver, Uri source, File out, byte[] buffer, long done, long total,
                                 Progress progress, AtomicBoolean cancelled) throws IOException {
        File folder = out.getParentFile();
        if (folder != null && !folder.isDirectory() && !folder.mkdirs()) {
            throw new IOException("can't make " + folder);
        }
        try (InputStream in = resolver.openInputStream(source); OutputStream to = new FileOutputStream(out)) {
            if (in == null) {
                throw new IOException("can't read " + out.getName());
            }
            long copied = 0;
            for (int read; (read = in.read(buffer)) > 0; ) {
                if (cancelled.get()) {
                    throw new Cancelled();
                }
                to.write(buffer, 0, read);
                copied += read;
                progress.copied(done + copied, total);
            }
        } catch (IOException e) {
            // A file cut short would count as copied the next time if its size came out right; it can't, but one
            // that failed is removed all the same.
            if (!out.delete() && out.exists()) {
                e.addSuppressed(new IOException("couldn't remove " + out));
            }
            throw e;
        }
    }

    private static void copyAssets(AssetManager assets, String path, File to) throws IOException {
        String[] names = assets.list(path);
        if (names == null || names.length == 0) {
            try (InputStream in = assets.open(path); OutputStream out = new FileOutputStream(to)) {
                byte[] buffer = new byte[64 * 1024];
                for (int read; (read = in.read(buffer)) > 0; ) {
                    out.write(buffer, 0, read);
                }
            }
            return;
        }
        if (!to.isDirectory() && !to.mkdirs()) {
            throw new IOException("can't make " + to);
        }
        for (String name : names) {
            copyAssets(assets, path + "/" + name, new File(to, name));
        }
    }

    static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                deleteTree(child);
            }
        }
        // A folder still holding what couldn't go stays; the rename over it then fails and says so.
        file.delete();
    }

    private static String readText(File file) throws IOException {
        try (InputStream in = new java.io.FileInputStream(file)) {
            return readAll(in);
        }
    }

    /** The file's text, empty when there is no such file or it can't be read. */
    static String readTextOrEmpty(File file) {
        try {
            return file.isFile() ? readText(file) : "";
        } catch (IOException e) {
            return "";
        }
    }

    private static String readAll(InputStream in) throws IOException {
        StringBuilder text = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(in, StandardCharsets.UTF_8))) {
            for (String line; (line = reader.readLine()) != null; ) {
                text.append(line).append('\n');
            }
        }
        return text.toString().trim();
    }

    static void writeText(File file, String text) throws IOException {
        writeBytes(file, text.getBytes(StandardCharsets.UTF_8));
    }

    static void writeBytes(File file, byte[] bytes) throws IOException {
        try (OutputStream out = new FileOutputStream(file)) {
            out.write(bytes);
        }
    }

    static void makeFolder(File folder) throws IOException {
        if (!folder.mkdirs() && !folder.isDirectory()) { // in this order: another thread may make it meanwhile
            throw new IOException("can't make " + folder);
        }
    }

    private static void rename(File from, File to) throws IOException {
        if (!from.renameTo(to)) {
            throw new IOException("couldn't rename " + from + " to " + to);
        }
    }
}
