package horizon.ahead;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;

/** What Horizon asks for, see src/horizons/ahead.h: land up to `radius` chunks around a chunk. */
record Wish(int x, int z, int radius, long number) {
    static final int MOST = 128;
    static final Wish NONE = new Wish(0, 0, 0, 0);

    static Wish read(Path folder) throws IOException {
        try {
            String[] word = Files.readString(folder.resolve("request.txt")).trim().split("\\s+");
            if (word.length != 5 || !word[0].equals("1")) {
                return NONE;
            }
            int radius = Integer.parseInt(word[3]);
            return new Wish(Integer.parseInt(word[1]), Integer.parseInt(word[2]), Math.clamp(radius, 0, MOST), Long.parseLong(word[4]));
        } catch (NoSuchFileException | NumberFormatException e) {
            return NONE;
        }
    }
}
