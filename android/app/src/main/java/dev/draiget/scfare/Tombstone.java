package dev.draiget.scfare;

import java.io.IOException;
import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/**
 * What Android's record of a native crash (a tombstone) says about where it happened: the signal, what the program or
 * its memory allocator said as it gave up, how many files and memory mappings were open (a process that reaches the
 * phone's limit of either fails at whatever needs the next one), and the threads' stacks, the crashed one's first. The
 * rest of the record stays out, as it holds pieces of the game's memory, where a FAF sign-in may be.
 *
 * <p>The record is a protobuf message, AOSP's system/core/debuggerd/proto/tombstone.proto.
 */
final class Tombstone {
    private Tombstone() {}

    static String read(byte[] record) throws IOException {
        StringBuilder signal = new StringBuilder();
        StringBuilder crashed = new StringBuilder();
        StringBuilder others = new StringBuilder();
        int mappings = 0;
        int files = 0;
        try {
            long crashedId = 0;
            for (Fields fields = new Fields(ByteBuffer.wrap(record)); fields.next(); ) {
                switch (fields.number) {
                    case 6 -> crashedId = fields.value;
                    case 10 -> signal(fields.body, signal);
                    case 14 -> signal.append("abort message: ").append(fields.text()).append('\n');
                    case 16 -> { // an entry of the threads' map: its number and the thread
                        Fields entry = fields.message();
                        long id = 0;
                        while (entry.next()) {
                            if (entry.number == 1) {
                                id = entry.value;
                            } else if (entry.number == 2) {
                                thread(entry.body, id, id == crashedId ? crashed : others);
                            }
                        }
                    }
                    case 17 -> ++mappings;
                    case 19 -> ++files;
                    default -> { }
                }
            }
        } catch (BufferUnderflowException | IllegalArgumentException e) {
            throw new IOException("not a record this app can read", e);
        }
        signal.append(files).append(" open files, ").append(mappings).append(" memory mappings\n");
        return signal.append(crashed).append(others).toString();
    }

    private static void signal(ByteBuffer message, StringBuilder text) throws IOException {
        long number = 0;
        String name = "";
        String code = "";
        boolean hasAddress = false;
        long address = 0;
        for (Fields fields = new Fields(message); fields.next(); ) {
            switch (fields.number) {
                case 1 -> number = fields.value;
                case 2 -> name = fields.text();
                case 4 -> code = fields.text();
                case 8 -> hasAddress = fields.value != 0;
                case 9 -> address = fields.value;
                default -> { }
            }
        }
        text.append("signal ").append(number).append(" (").append(name).append(", ").append(code).append(')')
            .append(hasAddress ? " at address 0x" + Long.toHexString(address) : "").append('\n');
    }

    private static void thread(ByteBuffer message, long id, StringBuilder text) throws IOException {
        text.append("\nthread ").append(id);
        int frame = 0;
        for (Fields fields = new Fields(message); fields.next(); ) {
            if (fields.number == 2) {
                text.append(" \"").append(fields.text()).append('"');
            } else if (fields.number == 4) {
                text.append(frame == 0 ? "\n" : "").append("  #").append(frame++).append(' ');
                frame(fields.body, text);
            }
        }
        text.append(frame == 0 ? "\n" : "");
    }

    /** As Android prints one: the address in its file, the file, the function, and the file's build. */
    private static void frame(ByteBuffer message, StringBuilder text) throws IOException {
        long address = 0;
        String function = "";
        long offset = 0;
        String file = "?";
        String build = "";
        for (Fields fields = new Fields(message); fields.next(); ) {
            switch (fields.number) {
                case 1 -> address = fields.value;
                case 4 -> function = fields.text();
                case 5 -> offset = fields.value;
                case 6 -> file = fields.text();
                case 8 -> build = fields.text();
                default -> { }
            }
        }
        text.append(file.substring(file.lastIndexOf('/') + 1)).append("+0x").append(Long.toHexString(address));
        if (!function.isEmpty()) {
            text.append(" (").append(function).append('+').append(offset).append(')');
        }
        if (!build.isEmpty()) {
            text.append(" BuildId ").append(build);
        }
        text.append('\n');
    }

    /** A message's fields, one after another. */
    private static final class Fields {
        private final ByteBuffer in;
        int number;
        long value; // of a number
        ByteBuffer body; // of a text or a message

        Fields(ByteBuffer message) {
            in = message.order(ByteOrder.LITTLE_ENDIAN);
        }

        boolean next() throws IOException {
            if (!in.hasRemaining()) {
                return false;
            }
            long key = varint();
            number = (int) (key >>> 3);
            switch ((int) (key & 7)) {
                case 0 -> value = varint();
                case 1 -> value = in.getLong();
                case 2 -> {
                    int length = (int) varint();
                    int end = in.position() + length;
                    body = in.duplicate();
                    body.limit(end);
                    in.position(end);
                }
                case 5 -> value = in.getInt();
                default -> throw new IOException("not a record this app can read");
            }
            return true;
        }

        String text() {
            return StandardCharsets.UTF_8.decode(body.duplicate()).toString();
        }

        Fields message() {
            return new Fields(body);
        }

        private long varint() {
            long number = 0;
            for (int shift = 0; shift < 64; shift += 7) {
                byte next = in.get();
                number |= (long) (next & 0x7f) << shift;
                if (next >= 0) {
                    break;
                }
            }
            return number;
        }
    }
}
