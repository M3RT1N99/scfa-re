package dev.draiget.scfare;

import static org.junit.Assert.*;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;

import org.junit.Test;

public class ReplayRequestTest {
    @Test public void activeVersionComesFromGameFilesNotTheApk() {
        assertEquals("3845", ReplayRequest.version("GameType = \"faf\"\nGameVersion = \"3845\"\nClientVersion = \"2026.12.004\"\n"));
        assertEquals("", ReplayRequest.version("ClientVersion = \"3845\"\n"));
        assertEquals("", ReplayRequest.version("GameVersion = \"3845x\""));
    }

    @Test public void onlyADebugBuildTakesAClientOfItsOwnKey() {
        assertTrue(ReplayRequest.trusted(true, false, false));
        assertTrue(ReplayRequest.trusted(true, true, false));
        assertTrue(ReplayRequest.trusted(false, true, true));
        assertFalse(ReplayRequest.trusted(false, false, true));
        assertFalse(ReplayRequest.trusted(false, true, false));
        assertFalse(ReplayRequest.trusted(false, false, false));
    }

    @Test public void tokensExpireAndCanOnlyBeSpentOnce() {
        ReplayRequest.Token tokens = new ReplayRequest.Token();
        assertFalse(tokens.spend(null, 0));
        String first = tokens.issue(0);
        String next = tokens.issue(1);
        assertFalse(tokens.spend(first, 1));
        assertTrue(tokens.spend(next, 60001));
        assertFalse(tokens.spend(next, 60001));
        assertFalse(tokens.spend(tokens.issue(3), 60004));
    }

    @Test public void exactlyOneSourceAndNoArbitrarySwitches() {
        assertTrue(ReplayRequest.supported(ReplayRequest.EXTRA + "GAME_VERSION"));
        assertFalse(ReplayRequest.supported(ReplayRequest.EXTRA + "REJOIN_PEERS"));
        String[] live = {"/replay", "gpgnet://127.0.0.1:65535/23/Test.SCFAreplay"};
        assertTrue(ReplayRequest.valid(true, null, "scmp_009"));
        assertTrue(ReplayRequest.valid(false, live, null));
        assertFalse(ReplayRequest.valid(false, null, null));
        assertFalse(ReplayRequest.valid(true, live, null));
        assertFalse(ReplayRequest.valid(true, new String[]{"/hostgame"}, null));
        assertFalse(ReplayRequest.valid(false, new String[]{"/gpgnet", live[1]}, null));
        assertFalse(ReplayRequest.valid(false, live, ".."));
        assertFalse(ReplayRequest.valid(true, null, "../other"));
        for (String host : new String[]{"localhost:0", "127.0.0.1:65536", "example.org:1"}) {
            assertFalse(ReplayRequest.valid(false, new String[]{"/replay", "gpgnet://" + host + "/23/Test.SCFAreplay"}, null));
        }
    }

    @Test public void vaultReplaysKeepTheNameTheEngineDecodesThemBy() throws IOException {
        byte[] vault = "{\"uid\":1}\nAAAA".getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        byte[] raw = "Supreme Commander v1.50.3599\0".getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        assertEquals("client.fafreplay",
            ReplayRequest.cacheName(ReplayRequest.copy(new ByteArrayInputStream(vault), new ByteArrayOutputStream(), 64)));
        assertEquals("client.scfareplay",
            ReplayRequest.cacheName(ReplayRequest.copy(new ByteArrayInputStream(raw), new ByteArrayOutputStream(), 64)));
    }

    @Test public void replayCopyIsBoundedEvenWhenTheProviderGivesNoSize() throws IOException {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        ReplayRequest.copy(new ByteArrayInputStream(new byte[8]), output, 8);
        assertEquals(8, output.size());
        for (int length : new int[]{0, 9}) {
            assertThrows(IOException.class, () -> ReplayRequest.copy(new ByteArrayInputStream(new byte[length]), output, 8));
        }
    }
}
