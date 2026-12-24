package horizon.ahead;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.StandardOpenOption;

/** Writes an area of 8 by 8 chunks as a file of level 0 of src/horizons/world.c. */
final class AreaFile {
    static final int SIDE = 8;
    private static final int MAGIC = 0x56485541, VERSION = 9, KINDS = 8, RECORD = 4 * (4 + KINDS + Column.SIDE), OWN = 1;

    private AreaFile() { }

    static void write(Path folder, int x, int z, Surface[] chunk) throws IOException {
        int nodes = 0, bytes = 16;
        for (Surface s : chunk) {
            for (Surface.Node n : s.node) {
                if (n != null && n.total() > 0) {
                    nodes++;
                    bytes += RECORD + n.total() * 8;
                }
            }
        }
        ByteBuffer out = ByteBuffer.allocate(bytes).order(ByteOrder.LITTLE_ENDIAN);
        out.putInt(MAGIC).putInt(VERSION).putInt(RECORD).putInt(nodes);
        for (int i = 0; i < chunk.length; i++) {
            for (int y = 0; y < chunk[i].node.length; y++) {
                Surface.Node n = chunk[i].node[y];
                if (n == null || n.total() == 0) {
                    continue;
                }
                out.putInt(x * SIDE + i % SIDE).putInt(y).putInt(z * SIDE + i / SIDE).putInt(OWN);
                for (int count : n.count) out.putInt(count);
                for (int row : n.columns) out.putInt(row);
                for (int k = 0; k < KINDS; k++) {
                    for (int s = 0; s < n.count[k] * 2; s++) out.putInt(n.of[k][s]);
                }
            }
        }
        out.flip();
        // Horizon only sees the file once all of it is there.
        Path fresh = folder.resolve("area.new"), file = folder.resolve("v0." + x + "." + z + ".bin");
        try (FileChannel to = FileChannel.open(fresh, StandardOpenOption.CREATE, StandardOpenOption.TRUNCATE_EXISTING, StandardOpenOption.WRITE)) {
            while (out.hasRemaining()) to.write(out);
        }
        Files.move(fresh, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
    }
}
