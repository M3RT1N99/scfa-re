package dev.draiget.scfare;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import android.net.wifi.WifiManager;
import android.os.SystemClock;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.Closeable;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.HttpURLConnection;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.InterfaceAddress;
import java.net.MulticastSocket;
import java.net.NetworkInterface;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Queue;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicLong;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import java.util.function.Function;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * The game's files from a computer on the same network that shares them (the game's Options > Share to phone,
 * src/online/PhoneShare.h, docs/PHONE_SHARE.md). The computer announces itself as LocalSend does, to LocalSend's
 * multicast group on a port of its own, and gives its files through LocalSend's download API once the PIN on its
 * screen is right: Forged Alliance's as fa/<folder>/..., FAF's as faf/bin/init_faf.lua and faf/gamedata/<package>.nx2.
 */
final class PcShare {
    static final int PORT = 53318;
    private static final String GROUP = "224.0.0.167";
    /** A computer not heard from for this long has stopped sharing or left the network. */
    private static final long GONE_MS = 5_000;
    /** The pauses between the tries at a file; the last one repeats. */
    private static final long[] RETRY_MS = {1_000, 3_000, 5_000};
    /** A transfer gives up once nothing has come in for this long: a phone that lost its Wi-Fi finds back sooner. */
    private static final long PATIENCE_MS = 120_000;
    /** Files taken at once: most of the game's are small, so the network would idle while the next one is asked for. */
    private static final int AT_ONCE = 4;
    private static final Pattern IPV4 = Pattern.compile("(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})\\.(\\d{1,3})");

    private PcShare() {}

    /** A computer that shares, as its announcement or a link names it. */
    static final class Pc {
        final String name;
        final String host;
        final int port;

        Pc(String name, String host, int port) {
            this.name = name;
            this.host = host;
            this.port = port;
        }
    }

    /** One of the computer's files. */
    static final class Shared {
        final String id;
        final String name;
        final long size;

        Shared(String id, String name, long size) {
            this.id = id;
            this.name = name;
            this.size = size;
        }
    }

    /** What the computer gives for the PIN: its files, for a session of their own. */
    static final class Offer {
        /** The computer's name, which a stopped transfer goes on with. */
        final String name;
        final List<Shared> files;
        private final String host;
        private final int port;
        private final String session;

        Offer(String name, String host, int port, String session, List<Shared> files) {
            this.name = name;
            this.host = host;
            this.port = port;
            this.session = session;
            this.files = files;
        }

        /** The file named `name`, or null. */
        Shared find(String name) {
            for (Shared file : files) {
                if (file.name.equals(name)) {
                    return file;
                }
            }
            return null;
        }

        String url(Shared file) {
            return "http://" + host + ":" + port + "/api/localsend/v2/download?sessionId=" + session + "&fileId="
                + file.id;
        }
    }

    /** The computer refused the PIN. */
    static final class WrongPin extends IOException {
        WrongPin() {
            super("wrong PIN");
        }
    }

    /** The computer's files for `pin`: LocalSend's prepare-download. */
    static Offer prepare(String host, int port, String pin) throws IOException {
        URL url = new URL("http", host, port,
            "/api/localsend/v2/prepare-download?pin=" + URLEncoder.encode(pin, StandardCharsets.UTF_8));
        HttpURLConnection connection = (HttpURLConnection) url.openConnection();
        try {
            connection.setRequestMethod("POST");
            connection.setConnectTimeout(10_000);
            connection.setReadTimeout(30_000);
            connection.setDoOutput(true);
            connection.setFixedLengthStreamingMode(0);
            int status = connection.getResponseCode();
            if (status == HttpURLConnection.HTTP_UNAUTHORIZED) {
                throw new WrongPin();
            }
            if (status != HttpURLConnection.HTTP_OK) {
                throw new IOException("HTTP " + status + " from the computer");
            }
            JSONObject answer;
            try (InputStream in = connection.getInputStream()) {
                answer = new JSONObject(new String(readAll(in), StandardCharsets.UTF_8));
            }
            JSONObject listed = answer.getJSONObject("files");
            List<Shared> files = new ArrayList<>();
            for (Iterator<String> ids = listed.keys(); ids.hasNext(); ) {
                JSONObject file = listed.getJSONObject(ids.next());
                files.add(new Shared(file.getString("id"), file.getString("fileName"), file.getLong("size")));
            }
            String name = answer.getJSONObject("info").optString("alias", host);
            return new Offer(name, host, port, answer.getString("sessionId"), files);
        } catch (JSONException e) {
            throw new IOException("the computer's answer isn't a share's", e);
        } finally {
            connection.disconnect();
        }
    }

    /**
     * `files`, AT_ONCE of them at a time, each to where `place` puts it; `progress` hears the bytes of all of them that
     * are in, from one thread at a time. A dropped connection is tried again from where it stopped, as long as anything
     * came in lately. The first file that can't be had ends the others, and says why.
     */
    static void fetch(Offer offer, List<Shared> files, Function<Shared, File> place, FafFiles.Bytes progress,
                      AtomicBoolean cancelled) throws IOException {
        Queue<Shared> left = new ConcurrentLinkedQueue<>(files);
        AtomicReference<IOException> failure = new AtomicReference<>();
        BooleanSupplier stopped = () -> cancelled.get() || failure.get() != null;
        AtomicLong heard = new AtomicLong(SystemClock.elapsedRealtime());
        long[] all = {0};
        Runnable taker = () -> {
            try {
                for (Shared file; (file = left.poll()) != null; ) {
                    long[] counted = {0};
                    fetch(offer, file, place.apply(file), heard, bytes -> {
                        heard.set(SystemClock.elapsedRealtime());
                        synchronized (all) {
                            all[0] += bytes - counted[0];
                            counted[0] = bytes;
                            progress.downloaded(all[0]);
                        }
                    }, stopped);
                }
            } catch (IOException e) {
                failure.compareAndSet(null, e);
            } catch (RuntimeException | Error e) {
                failure.compareAndSet(null, new IOException(e.toString(), e));
            }
        };
        CompletableFuture<?>[] takers = new CompletableFuture<?>[AT_ONCE];
        Arrays.setAll(takers, i -> CompletableFuture.runAsync(taker, work -> new Thread(work, "share " + i).start()));
        CompletableFuture.allOf(takers).join();
        if (failure.get() != null) {
            throw failure.get();
        }
    }

    /**
     * `file` into `out` from where an earlier try left it (a Range request), tried again after a dropped connection
     * until none of the transfer's files got anything for PATIENCE_MS (`heard` is when one last did); `progress` hears
     * the bytes of the file that are in.
     */
    private static void fetch(Offer offer, Shared file, File out, AtomicLong heard, FafFiles.Bytes progress,
                              BooleanSupplier stopped) throws IOException {
        if (out.length() > file.size) {
            out.delete(); // not this file's start
        }
        GameFiles.makeFolder(out.getParentFile());
        for (int attempt = 0; ; attempt++) {
            long before = out.length();
            try {
                fetchOnce(offer.url(file), file.size, out, progress, stopped);
                return;
            } catch (Final | FileNotFoundException e) {
                throw e; // FileNotFoundException: the phone's storage won't take the file
            } catch (IOException e) {
                if (SystemClock.elapsedRealtime() - heard.get() >= PATIENCE_MS) {
                    throw new IOException("the computer no longer answers", e);
                }
                if (out.length() > before) {
                    attempt = 0;
                }
                pause(RETRY_MS[Math.min(attempt, RETRY_MS.length - 1)], stopped);
            }
        }
    }

    /** Waits `ms`, or until `stopped` ends it. */
    static void pause(long ms, BooleanSupplier stopped) throws Cancelled {
        for (long end = SystemClock.elapsedRealtime() + ms; SystemClock.elapsedRealtime() < end; ) {
            if (stopped.getAsBoolean()) {
                throw new Cancelled();
            }
            SystemClock.sleep(50);
        }
    }

    /** A failure that another try wouldn't mend. */
    private static class Final extends IOException {
        Final(String message, Throwable cause) {
            super(message, cause);
        }
    }

    /** An answer that isn't the file: the share ended or never had it. */
    private static final class Status extends Final {
        Status(int status) {
            super(status == HttpURLConnection.HTTP_FORBIDDEN ? "the computer stopped sharing"
                : "HTTP " + status + " from the computer", null);
        }
    }

    static final class Cancelled extends Final {
        Cancelled() {
            super("cancelled", null);
        }
    }

    private static void fetchOnce(String url, long size, File out, FafFiles.Bytes progress, BooleanSupplier stopped)
        throws IOException {
        if (stopped.getAsBoolean()) {
            throw new Cancelled();
        }
        long from = out.length();
        if (from == size) {
            progress.downloaded(size);
            return;
        }
        HttpURLConnection connection = (HttpURLConnection) new URL(url).openConnection();
        try {
            connection.setConnectTimeout(10_000);
            connection.setReadTimeout(15_000);
            if (from > 0) {
                connection.setRequestProperty("Range", "bytes=" + from + "-");
            }
            int status = connection.getResponseCode();
            if (status == HttpURLConnection.HTTP_UNAVAILABLE) {
                throw new IOException("the computer has too many connections"); // until some end: worth another try
            }
            boolean resumed = status == HttpURLConnection.HTTP_PARTIAL;
            if (status != HttpURLConnection.HTTP_OK && !resumed) {
                throw new Status(status);
            }
            long start = resumed ? from : 0;
            long got = 0;
            byte[] buffer = new byte[256 * 1024];
            try (InputStream in = connection.getInputStream(); OutputStream to = new FileOutputStream(out, resumed)) {
                for (int read; (read = in.read(buffer)) > 0; ) {
                    if (stopped.getAsBoolean()) {
                        throw new Cancelled();
                    }
                    try {
                        to.write(buffer, 0, read);
                    } catch (IOException e) {
                        throw new Final(e.getMessage(), e); // the phone's storage, full for one
                    }
                    got += read;
                    progress.downloaded(start + got);
                }
            }
            if (start + got != size) {
                throw new IOException(out.getName() + " stopped at " + (start + got) + " of " + size + " bytes");
            }
        } finally {
            connection.disconnect(); // one whose answer was read to its end waits for the next file
        }
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buffer = new byte[16 * 1024];
        for (int read; (read = in.read(buffer)) > 0; ) {
            out.write(buffer, 0, read);
        }
        return out.toByteArray();
    }

    /** The computer of a transfer that didn't end: it failed, or the app was closed during it. */
    static final class Unfinished {
        private static final String HOST = "host";
        private static final String PORT = "port";
        private static final String PIN = "pin";

        final String host;
        final int port;
        final String pin;

        private Unfinished(String host, int port, String pin) {
            this.host = host;
            this.port = port;
            this.pin = pin;
        }

        private static SharedPreferences kept(Context context) {
            return context.getSharedPreferences("unfinished_share", Context.MODE_PRIVATE);
        }

        /** Null when there is none. */
        static Unfinished get(Context context) {
            SharedPreferences kept = kept(context);
            String host = kept.getString(HOST, null);
            return host == null ? null : new Unfinished(host, kept.getInt(PORT, 0), kept.getString(PIN, ""));
        }

        static void keep(Context context, String host, int port, String pin) {
            kept(context).edit().putString(HOST, host).putInt(PORT, port).putString(PIN, pin).apply();
        }

        static void forget(Context context) {
            kept(context).edit().clear().apply();
        }
    }

    /** The computer a link from its page names (scfare://share?host=&port=&pin=&name=), or null. */
    static Pc fromLink(Uri link) {
        if (link == null || !"scfare".equals(link.getScheme()) || !"share".equals(link.getHost())) {
            return null;
        }
        String host = link.getQueryParameter("host");
        int port = parsePort(link.getQueryParameter("port"));
        if (host == null || host.isEmpty() || port <= 0) {
            return null;
        }
        String name = link.getQueryParameter("name");
        return new Pc(name != null && !name.isEmpty() ? name : host, host, port);
    }

    /** "1-65535" as a port, else -1. */
    static int parsePort(String text) {
        try {
            int port = Integer.parseInt(text == null ? "" : text.trim());
            return port > 0 && port <= 65535 ? port : -1;
        } catch (NumberFormatException e) {
            return -1;
        }
    }

    /**
     * Whether `host` is an address on a local network: in the subnet of one of the phone's own networks, or in
     * RFC 1918's or the link-local range. A link from a web page may name only such a one, so a page can't send the app
     * to a server elsewhere.
     */
    static boolean isLocal(String host) {
        Matcher parts = IPV4.matcher(host == null ? "" : host);
        if (!parts.matches()) {
            return false;
        }
        int[] b = new int[4];
        int address = 0;
        for (int i = 0; i < 4; i++) {
            b[i] = Integer.parseInt(parts.group(i + 1));
            if (b[i] > 255) {
                return false;
            }
            address = (address << 8) | b[i];
        }
        if (b[0] == 10 || (b[0] == 172 && b[1] >= 16 && b[1] <= 31) || (b[0] == 192 && b[1] == 168)
            || (b[0] == 169 && b[1] == 254)) {
            return true;
        }
        try {
            for (NetworkInterface network : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!network.isUp() || network.isLoopback()) {
                    continue;
                }
                for (InterfaceAddress own : network.getInterfaceAddresses()) {
                    byte[] bytes = own.getAddress().getAddress();
                    int prefix = own.getNetworkPrefixLength();
                    if (bytes.length != 4 || prefix < 8 || prefix > 32) {
                        continue; // IPv6, or a prefix that would take in much of the internet
                    }
                    int ours = ((bytes[0] & 0xFF) << 24) | ((bytes[1] & 0xFF) << 16) | ((bytes[2] & 0xFF) << 8)
                        | (bytes[3] & 0xFF);
                    int mask = prefix == 32 ? -1 : ~(-1 >>> prefix);
                    if ((ours & mask) == (address & mask)) {
                        return true;
                    }
                }
            }
        } catch (IOException e) {
            // No list of the phone's networks: only the private ranges above count.
        }
        return false;
    }

    /**
     * Lists the computers that share on this network from their announcements, until closed: `found` hears the list,
     * by name, on the finder's thread each time it changes.
     */
    static final class Finder implements Closeable {
        private final WifiManager.MulticastLock lock;
        private final AtomicBoolean stop = new AtomicBoolean();
        private final Thread thread;
        private volatile MulticastSocket socket;

        Finder(Context context, Consumer<List<Pc>> found) {
            WifiManager wifi = context.getApplicationContext().getSystemService(WifiManager.class);
            // Many phones drop multicast while no app holds this lock, to save power.
            lock = wifi != null ? wifi.createMulticastLock("scfa-re share") : null;
            if (lock != null) {
                lock.setReferenceCounted(false);
                lock.acquire();
            }
            thread = new Thread(() -> listen(found), "share finder");
            thread.start();
        }

        private void listen(Consumer<List<Pc>> found) {
            Map<String, Pc> pcs = new LinkedHashMap<>();
            Map<String, Long> heard = new LinkedHashMap<>();
            try (MulticastSocket s = new MulticastSocket(PORT)) {
                socket = s;
                s.setSoTimeout(1000);
                InetSocketAddress group = new InetSocketAddress(InetAddress.getByName(GROUP), PORT);
                for (NetworkInterface network : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                    try {
                        if (network.isUp() && network.supportsMulticast() && !network.isLoopback()) {
                            s.joinGroup(group, network);
                        }
                    } catch (IOException e) {
                        // A network without IPv4 multicast (mobile data, a VPN): the others still hear.
                    }
                }
                byte[] buffer = new byte[4096];
                while (!stop.get()) {
                    DatagramPacket packet = new DatagramPacket(buffer, buffer.length);
                    boolean changed = false;
                    try {
                        s.receive(packet);
                        Pc pc = announced(packet);
                        if (pc != null) {
                            String key = pc.host + ":" + pc.port;
                            changed = !pcs.containsKey(key);
                            pcs.put(key, pc);
                            heard.put(key, System.currentTimeMillis());
                        }
                    } catch (SocketTimeoutException e) {
                        // a second without an announcement: time to drop the ones gone
                    }
                    long now = System.currentTimeMillis();
                    for (Iterator<Map.Entry<String, Long>> it = heard.entrySet().iterator(); it.hasNext(); ) {
                        Map.Entry<String, Long> entry = it.next();
                        if (now - entry.getValue() > GONE_MS) {
                            pcs.remove(entry.getKey());
                            it.remove();
                            changed = true;
                        }
                    }
                    if (changed) {
                        List<Pc> list = new ArrayList<>(pcs.values());
                        list.sort((a, b) -> a.name.compareToIgnoreCase(b.name));
                        found.accept(list);
                    }
                }
            } catch (IOException e) {
                // Closed, or no network to listen on: the address can still be entered by hand.
            }
        }

        /** The computer an announcement names: one that shares over HTTP (LocalSend's form), from the sender's address. */
        private static Pc announced(DatagramPacket packet) {
            try {
                JSONObject message = new JSONObject(
                    new String(packet.getData(), packet.getOffset(), packet.getLength(), StandardCharsets.UTF_8));
                int port = message.optInt("port", -1);
                if (!message.optBoolean("download") || !"http".equals(message.optString("protocol")) || port <= 0
                    || port > 65535) {
                    return null;
                }
                String host = packet.getAddress().getHostAddress();
                String name = message.optString("alias", host);
                return new Pc(name.isEmpty() ? host : name, host, port);
            } catch (JSONException e) {
                return null;
            }
        }

        @Override
        public void close() {
            stop.set(true);
            MulticastSocket s = socket;
            if (s != null) {
                s.close(); // ends a receive at once
            }
            if (lock != null) {
                lock.release();
            }
        }
    }
}
