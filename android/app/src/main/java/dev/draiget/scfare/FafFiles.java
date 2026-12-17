package dev.draiget.scfare;

import android.content.Context;
import android.os.StatFs;
import android.os.SystemClock;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.regex.Pattern;
import java.util.zip.ZipFile;

/**
 * FAF's game files from FAF's own servers, for a phone without FAF's client and without a sign-in: the game version FAF
 * released last (FAForever/fa's latest release, once FAF's updater has its files), its packages and its init file as
 * FAF's updater publishes them (tools/parity-data/common.py: {@code <package>.<version>.nx2}, {@code
 * init_faf_<version>.lua}), put into FAF's data folder in FAF's own layout (bin/init_faf.lua, gamedata/, fa_path.lua),
 * as scfa-re-setup lays them out on a computer (tools/cmd/scfa-re-setup/gamefiles.go). One request at a time, a second
 * apart, as tools/parity-data asks of FAF's servers. A package a computer's share has at FAF's size comes from the
 * computer instead (PcShare), unpaced.
 */
final class FafFiles {
    private static final String GAME_URL = "https://content.faforever.com/faf/updaterNew/updates_faf_files/";
    private static final String LATEST_URL = "https://api.github.com/repos/FAForever/fa/releases/latest";
    /** The first page: GitHub lists the highest numbers there. */
    private static final String TAGS_URL = "https://api.github.com/repos/FAForever/fa/tags?per_page=100";
    /** A game version's tag is a number and nothing else: "3840", not "v1.5.3634" or "patch_3608". */
    private static final Pattern VERSION = Pattern.compile("\\d{4,6}");
    /** Lower versions tried when FAF's updater doesn't have the latest release's files yet: a deploy lags its tag. */
    private static final int LOWER_TRIES = 5;
    /** The packages FAF's init file mounts (tools/parity-data/prewarm.py); a version may leave out all but two. */
    private static final String[] PACKAGES = {"effects", "env", "etc", "loc", "lua", "meshes", "mods", "projectiles",
        "textures", "units"};
    private static final Set<String> REQUIRED = Set.of("lua", "units");
    private static final long REQUEST_GAP_MS = 1000;
    /** The waits before each try again after a dropped connection; a download goes on from where it stopped. */
    private static final long[] RETRY_MS = {2_000, 5_000, 15_000, 30_000};

    private static long sLastRequest;

    private final String userAgent;
    /** fa_path.lua's ClientVersion, as scfa-re-setup writes its own. */
    private final String client;
    private final AtomicBoolean cancelled;

    FafFiles(String appVersion, AtomicBoolean cancelled) {
        this.cancelled = cancelled;
        userAgent = "scfa-re-android/" + appVersion + " (+https://github.com/Draiget/scfa-re)";
        client = "scfa-re-android " + appVersion;
    }

    /** An answer of FAF's servers or GitHub's that isn't the file: its HTTP status. */
    static final class StatusException extends IOException {
        final int status;

        StatusException(int status, String url) {
            super("HTTP " + status + " from " + url);
            this.status = status;
        }
    }

    /**
     * The game version to download: FAF's latest release, or the highest version below it FAF's updater has when the
     * release isn't on it yet.
     */
    int newest() throws IOException {
        String tag;
        try {
            tag = new JSONObject(github(LATEST_URL)).getString("tag_name");
        } catch (JSONException e) {
            throw new IOException("GitHub's answer has no release of FAForever/fa", e);
        }
        if (!VERSION.matcher(tag).matches()) {
            throw new IOException("FAForever/fa's latest release is " + tag + ", not a game version");
        }
        int latest = Integer.parseInt(tag);
        if (onUpdater(latest)) {
            return latest;
        }
        List<Integer> lower = new ArrayList<>();
        try {
            JSONArray tags = new JSONArray(github(TAGS_URL));
            for (int i = 0; i < tags.length(); ++i) {
                String name = tags.getJSONObject(i).optString("name");
                if (VERSION.matcher(name).matches() && Integer.parseInt(name) < latest) {
                    lower.add(Integer.parseInt(name));
                }
            }
        } catch (JSONException e) {
            throw new IOException("GitHub's answer has no tags of FAForever/fa", e);
        }
        Collections.sort(lower, Collections.reverseOrder());
        for (int version : lower.subList(0, Math.min(LOWER_TRIES, lower.size()))) {
            if (onUpdater(version)) {
                return version;
            }
        }
        throw new IOException("FAF's updater has no files of version " + latest + " or the ones below it yet");
    }

    /**
     * Downloads `version` into FAF's data folder: into a ".part" folder first, which a download that was stopped goes
     * on from, put into place when every file is in. A package the computer's share `pc` (or null) has at the
     * size FAF publishes comes from the computer; FAF still names the version and the sizes, and gives the init file.
     */
    GameFiles.Result download(Context context, int version, PcShare.Offer pc, GameFiles.Progress progress) {
        File part = GameFiles.part(GameFiles.faf(context));
        File gamedata = new File(part, "gamedata");
        try {
            // Files another version's download left are that version's.
            File stamp = new File(part, ".version");
            if (part.isDirectory() && !Integer.toString(version).equals(GameFiles.readTextOrEmpty(stamp))) {
                GameFiles.deleteTree(part);
            }
            GameFiles.makeFolder(gamedata);
            GameFiles.writeText(stamp, Integer.toString(version));

            // What each package weighs; a package this version doesn't publish is left out.
            Map<String, Long> sizes = new LinkedHashMap<>();
            long total = 0;
            long needed = 0;
            for (String name : PACKAGES) {
                long size;
                try {
                    size = length(GAME_URL + name + "." + version + ".nx2");
                } catch (StatusException e) {
                    if (e.status == 404 && !REQUIRED.contains(name)) {
                        continue;
                    }
                    throw e;
                }
                if (cancelled.get()) {
                    return GameFiles.Result.of(GameFiles.Result.Status.CANCELLED);
                }
                sizes.put(name, size);
                File file = new File(gamedata, name + ".nx2");
                total = size < 0 || total < 0 ? -1 : total + size;
                if (!(file.isFile() && file.length() == size)) {
                    needed += Math.max(0, size - new File(file.getPath() + ".part").length());
                }
            }
            long room = new StatFs(GameFiles.home(context).getPath()).getAvailableBytes() - 256L * 1024 * 1024;
            if (total >= 0 && needed > room) {
                return GameFiles.Result.noRoom(needed - Math.max(room, 0));
            }

            long done = 0;
            for (Map.Entry<String, Long> entry : sizes.entrySet()) {
                File file = new File(gamedata, entry.getKey() + ".nx2");
                long size = entry.getValue();
                if (!(file.isFile() && file.length() == size)) {
                    long before = done;
                    long all = total;
                    Bytes heard = bytes -> progress.copied(before + bytes, all);
                    String url = GAME_URL + entry.getKey() + "." + version + ".nx2";
                    PcShare.Shared shared = pc != null ? pc.find("faf/gamedata/" + entry.getKey() + ".nx2") : null;
                    boolean had = false;
                    if (shared != null && shared.size == size) {
                        try {
                            downloadPackage(pc.url(shared), file, size, heard);
                            had = true;
                        } catch (PcShare.Cancelled e) {
                            throw e;
                        } catch (IOException e) {
                            pc = null; // it stopped sharing or left: the rest comes from FAF's server
                        }
                    }
                    if (!had) {
                        downloadPackage(url, file, size, heard);
                    }
                }
                done += size;
                progress.copied(done, total);
            }

            File init = new File(new File(part, "bin"), "init_faf.lua");
            GameFiles.makeFolder(init.getParentFile());
            GameFiles.writeBytes(init, bytes(GAME_URL + "init_faf_" + version + ".lua"));
            GameFiles.writeFaPath(new File(part, "fa_path.lua"), GameFiles.fa(context), version, client);
            return GameFiles.put(part, GameFiles.faf(context), cancelled);
        } catch (PcShare.Cancelled e) {
            return GameFiles.Result.of(GameFiles.Result.Status.CANCELLED);
        } catch (IOException | RuntimeException e) {
            return GameFiles.Result.failed(String.valueOf(e.getMessage()));
        }
    }

    /** Whether FAF's updater has `version`'s files: its init file, which is the last of them. */
    private boolean onUpdater(int version) throws IOException {
        try {
            length(GAME_URL + "init_faf_" + version + ".lua");
            return true;
        } catch (StatusException e) {
            if (e.status == 404) {
                return false;
            }
            throw e;
        }
    }

    private String github(String url) throws IOException {
        try {
            return new String(bytes(url), StandardCharsets.UTF_8);
        } catch (StatusException e) {
            if (e.status == 403 || e.status == 429) {
                // Without a key GitHub answers 60 requests an hour from one address, which a phone may share.
                throw new IOException("GitHub's limit for this network is used up; try again in an hour", e);
            }
            throw e;
        }
    }

    interface Bytes {
        void downloaded(long bytes);
    }

    /** One request at a time, a second apart. */
    private void pace() throws IOException {
        synchronized (FafFiles.class) {
            PcShare.pause(sLastRequest + REQUEST_GAP_MS - SystemClock.elapsedRealtime(), cancelled::get);
            sLastRequest = SystemClock.elapsedRealtime();
        }
    }

    /** A computer's share on this network, not a server on the internet. */
    private static boolean isNearby(String url) {
        return url.startsWith("http://");
    }

    private HttpURLConnection open(String url, String method, long from) throws IOException {
        boolean nearby = isNearby(url);
        if (!nearby) {
            pace(); // FAF's servers and GitHub's; a computer on this network needn't be spared
        }
        HttpURLConnection connection = (HttpURLConnection) new URL(url).openConnection();
        connection.setRequestMethod(method);
        connection.setConnectTimeout(nearby ? 10_000 : 30_000);
        connection.setReadTimeout(nearby ? 15_000 : 60_000);
        connection.setRequestProperty("User-Agent", userAgent);
        if (from > 0) {
            connection.setRequestProperty("Range", "bytes=" + from + "-");
        }
        int status = connection.getResponseCode();
        if (status != HttpURLConnection.HTTP_OK && status != HttpURLConnection.HTTP_PARTIAL) {
            connection.disconnect();
            throw new StatusException(status, url);
        }
        return connection;
    }

    /** The file's length, -1 when the server doesn't say it. */
    private long length(String url) throws IOException {
        return withRetries(url, () -> {
            HttpURLConnection connection = open(url, "HEAD", 0);
            try {
                return connection.getContentLengthLong();
            } finally {
                connection.disconnect();
            }
        });
    }

    private byte[] bytes(String url) throws IOException {
        return withRetries(url, () -> {
            HttpURLConnection connection = open(url, "GET", 0);
            try (InputStream in = connection.getInputStream()) {
                ByteArrayOutputStream out = new ByteArrayOutputStream();
                byte[] buffer = new byte[64 * 1024];
                for (int read; (read = in.read(buffer)) > 0; ) {
                    out.write(buffer, 0, read);
                }
                return out.toByteArray();
            } finally {
                connection.disconnect();
            }
        });
    }

    /**
     * Downloads `url` to `file` through `file`.part, which a dropped connection (or a later start) goes on from with a
     * Range request; a package goes into place only whole, as an archive that opens.
     */
    private void downloadPackage(String url, File file, long size, Bytes progress) throws IOException {
        File part = new File(file.getPath() + ".part");
        if (size >= 0 && part.length() > size) {
            part.delete(); // not this file's start
        }
        // A part already whole (the app ended before it went into place) needs no request, which would be refused.
        withRetries(url, () -> size >= 0 && part.length() == size ? null : fetch(url, file, part, progress));
        try {
            new ZipFile(part).close();
        } catch (IOException e) {
            // An error page or a cut file can't go into place: the next try starts it over.
            part.delete();
            throw new IOException(file.getName() + " came incomplete: " + e.getMessage(), e);
        }
        if (!part.renameTo(file)) {
            throw new IOException("couldn't rename " + part + " to " + file);
        }
    }

    /** One try at `url`, from where `part` stopped. */
    private Void fetch(String url, File file, File part, Bytes progress) throws IOException {
        long from = part.length();
        HttpURLConnection connection = open(url, "GET", from);
        try (InputStream in = connection.getInputStream()) {
            // A server that sends the whole file for a Range request starts it over.
            boolean resumed = from > 0 && connection.getResponseCode() == HttpURLConnection.HTTP_PARTIAL;
            long expected = connection.getContentLengthLong();
            long start = resumed ? from : 0;
            long got = 0;
            byte[] buffer = new byte[256 * 1024];
            try (OutputStream out = new FileOutputStream(part, resumed)) {
                for (int read; (read = in.read(buffer)) > 0; ) {
                    if (cancelled.get()) {
                        throw new PcShare.Cancelled();
                    }
                    out.write(buffer, 0, read);
                    got += read;
                    progress.downloaded(start + got);
                }
            }
            if (expected >= 0 && got != expected) {
                throw new IOException(file.getName() + " stopped at " + (start + got) + " bytes");
            }
        } finally {
            connection.disconnect();
        }
        return null;
    }

    private interface Request<T> {
        T run() throws IOException;
    }

    /**
     * `request` again after a dropped connection; an answer with a status, or a cancel, is final. A computer nearby
     * gets fewer tries: FAF's server has what it doesn't give.
     */
    private <T> T withRetries(String url, Request<T> request) throws IOException {
        int retries = isNearby(url) ? 2 : RETRY_MS.length;
        for (int attempt = 0; ; ++attempt) {
            try {
                return request.run();
            } catch (StatusException | PcShare.Cancelled e) {
                throw e;
            } catch (IOException e) {
                if (attempt == retries) {
                    throw new IOException(url + ": " + e.getMessage(), e);
                }
                PcShare.pause(RETRY_MS[attempt], cancelled::get);
            }
        }
    }
}
