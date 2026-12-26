package dev.draiget.scfare;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.UUID;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** The subset of the Android launcher protocol that can start a replay. */
final class ReplayRequest {
    static final String CLIENT = "com.faforever.rustclient";
    static final String EXTRA = "dev.draiget.scfare.extra.";
    static final String ACTION = "dev.draiget.scfare.action.PLAY";
    static final int MAX_BYTES = 256 * 1024 * 1024;
    private static final Pattern VERSION = Pattern.compile("(?m)^GameVersion = \"([0-9]{4,6})\"$");
    private static final Pattern LIVE = Pattern.compile(
        "gpgnet://(?:127\\.0\\.0\\.1|localhost):([0-9]{1,5})/[0-9]{1,10}/[a-zA-Z0-9_.-]{1,64}\\.SCFAreplay");

    private ReplayRequest() {}

    /**
     * The released client always. A debug build of this app also takes a client signed with its own key, so that a
     * developer can try both together; a release build never does, whichever key it is signed with.
     */
    static boolean trusted(boolean releasedClient, boolean debugBuild, boolean sameSigner) {
        return releasedClient || (debugBuild && sameSigner);
    }

    /** Read the assignment GameFiles.writeFaPath wrote, without executing Lua. */
    static String version(String faPath) {
        Matcher match = VERSION.matcher(faPath);
        return match.find() ? match.group(1) : "";
    }

    static boolean supported(String key) {
        return key.equals(EXTRA + "TOKEN") || key.equals(EXTRA + "MAP") || key.equals(EXTRA + "GAME_VERSION")
            || key.equals(EXTRA + "LAUNCHER_ARGUMENTS");
    }

    static boolean valid(boolean file, String[] arguments, String map) {
        if (map != null && (!map.matches("[a-z0-9_.-]{1,64}") || map.matches("\\.+"))) {
            return false;
        }
        if (file) {
            return arguments == null || arguments.length == 0;
        }
        if (arguments == null || arguments.length != 2 || !"/replay".equals(arguments[0]) || arguments[1] == null) {
            return false;
        }
        Matcher match = LIVE.matcher(arguments[1]);
        if (!match.matches()) {
            return false;
        }
        int port = Integer.parseInt(match.group(1));
        return port > 0 && port <= 65535;
    }

    /** Copies at most `limit` bytes and returns the first one, which tells FAF's format from the game's. */
    static int copy(InputStream input, OutputStream output, int limit) throws IOException {
        byte[] buffer = new byte[65536];
        int total = 0;
        int first = -1;
        for (int count; (count = input.read(buffer)) != -1;) {
            if (count > limit - total) {
                throw new IOException("Replay is too large");
            }
            if (total == 0 && count > 0) {
                first = buffer[0] & 0xff;
            }
            output.write(buffer, 0, count);
            total += count;
        }
        if (total == 0) {
            throw new IOException("Replay is empty");
        }
        return first;
    }

    /** FAF's vault replays start with a JSON header line, and the engine decodes them only by their .fafreplay name. */
    static String cacheName(int firstByte) {
        return firstByte == '{' ? "client.fafreplay" : "client.scfareplay";
    }

    /** Only the most recent request from the signed client can start a game. */
    static final class Token {
        private String token;
        private long issued;

        synchronized String issue(long now) {
            token = UUID.randomUUID().toString();
            issued = now;
            return token;
        }

        synchronized boolean spend(String offered, long now) {
            if (token == null || !token.equals(offered)) {
                return false;
            }
            token = null;
            return now >= issued && now - issued <= 60_000;
        }
    }
}
