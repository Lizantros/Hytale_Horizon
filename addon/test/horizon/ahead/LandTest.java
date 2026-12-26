package horizon.ahead;

import java.awt.image.BufferedImage;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.CompletableFuture;

/** Land of a made-up generator, from the wish to the files. Argument: a new folder, where they stay for tests/ahead.sh. */
public final class LandTest {
    private static int made;
    private static long room = Land.SPARE;

    private static Look look(Look.Kind kind, float r, float g, float b) {
        Look look = new Look(kind);
        for (int f = 0; f < Look.FACES; f++) {
            look.face[f] = new Look.Face();
            look.face[f].rgb = new float[] {r, g, b};
        }
        return look;
    }

    private static final Look STONE = look(Look.Kind.CUBE, 0.5f, 0.5f, 0.53f), GRASS = look(Look.Kind.CUBE, 1, 1, 1),
        LEAVES = look(Look.Kind.LEAVES, 0.2f, 0.6f, 0.1f), WATER = look(Look.Kind.WATER, 1, 1, 1), LAVA = look(Look.Kind.LAVA, 1, 0.5f, 0.1f);

    static {
        GRASS.face[Look.UP].biome = 1;
        WATER.face[Look.UP].biome = 1;
        LAVA.shines = true;
    }

    static int height(int x, int z) {
        return 100 + (int) Math.round(12 * Math.sin(x / 20.0) * Math.cos(z / 25.0));
    }

    /** Hills of grass on stone, a lake up to 96, a cave under all of it, and a crown of leaves at each 32nd block. */
    private static Column hills(int cx, int cz) {
        return new Column() {
            @Override
            public Look at(int x, int y, int z) {
                int top = height(cx * 32 + x, cz * 32 + z);
                if (y > 60 && y < 70) return Look.AIR;
                if (y <= top) return y == top ? GRASS : STONE;
                if (y <= 96) return WATER;
                return Math.abs(x - 16) < 3 && Math.abs(z - 16) < 3 && y > top + 4 && y < top + 9 ? LEAVES : Look.AIR;
            }

            @Override
            public int waterTint(int x, int y, int z) {
                return 0x1983d9;
            }

            @Override
            public int tint(int x, int z) {
                return 0x40c020;
            }

            @Override
            public boolean empty(int y) {
                return y >= 128;
            }
        };
    }

    private static void ask(Path folder, int x, int z, int radius, int number) throws Exception {
        Files.writeString(folder.resolve("request.txt"), "1 " + x + " " + z + " " + radius + " " + number + "\n");
    }

    private static Set<String> files(Path folder) throws Exception {
        Set<String> names = new HashSet<>();
        try (var all = Files.list(folder)) {
            all.map(p -> p.getFileName().toString()).filter(n -> n.startsWith("v0.")).forEach(names::add);
        }
        return names;
    }

    private static void check(boolean fine, String what) {
        if (!fine) {
            throw new AssertionError(what);
        }
    }

    public static void main(String[] args) throws Exception {
        // How a chunk looks.
        Surface alone = new Surface(hills(0, 0));
        check(alone.node[1] == null && alone.node[2] == null, "the cave stays hidden");
        Surface.Node top = alone.node[3];
        check(top.count[Look.UP] + alone.node[2 + 1].count[7] >= 1024, "ground or water everywhere");
        check(top.count[6] > 20 && top.count[6] < 5 * 5 * 4, "leaves at the outside of the crown");
        check((top.of[Look.UP][1] & 0xffffff) == 0x20c040, "the color of the place, red in the lowest bits");
        check(new Surface(hills(2, 0)).node[3].of[7][1] == (255 << 24 | 0xd88319), "the color of the water of the place");
        for (Surface.Node n : alone.node) {
            for (int k = 0; n != null && k < n.of.length; k++) {
                for (int s = 0; s < n.count[k]; s++) check((n.of[k][s * 2 + 1] & Look.LIT) == 0, "no lamp shines here");
            }
        }
        check(Surface.octahedral(0, 1, 0) == 528, "upright as in voxels.c");

        // Lava that falls over a cliff at the side of a chunk: its top shines, and so do its sides, but not those within it.
        Column cliff = new Column() {
            @Override
            public Look at(int x, int y, int z) {
                return x < 8 && y < 60 || y < 40 ? STONE : x == 8 && z < 2 && y <= 60 ? LAVA : Look.AIR;
            }

            @Override
            public int waterTint(int x, int y, int z) {
                return 0;
            }

            @Override
            public int tint(int x, int z) {
                return 0;
            }

            @Override
            public boolean empty(int y) {
                return y >= 64;
            }
        };
        Surface fall = new Surface(cliff), before = new Surface(new Column() {
            @Override
            public Look at(int x, int y, int z) {
                return y < 40 ? STONE : Look.AIR;
            }

            @Override
            public int waterTint(int x, int y, int z) {
                return 0;
            }

            @Override
            public int tint(int x, int z) {
                return 0;
            }

            @Override
            public boolean empty(int y) {
                return y >= 64;
            }
        });
        fall.close(before, before, before, before);
        int falls = 0;
        for (int f : new int[] {Look.WEST, Look.EAST, Look.NORTH, Look.SOUTH}) {
            for (int i = 0; i < fall.node[1].count[f]; i++) {
                if (fall.node[1].of[f][i * 2] >>> 22 != 5) continue;
                falls++;
                check((fall.node[1].of[f][i * 2 + 1] & 0x70707) == 0x70707, "lava shines");
            }
        }
        check(falls == 2 * 21 + 21 + 21 + 2, "the sides of the fall: " + falls);
        check(fall.node[1].count[7] == 2, "and its top");

        // The mean of a picture leaves out what is transparent.
        BufferedImage image = new BufferedImage(2, 1, BufferedImage.TYPE_INT_ARGB);
        image.setRGB(0, 0, 0xffff8000);
        image.setRGB(1, 0, 0x0000ff00);
        float[] mean = Textures.mean(image);
        check(mean[0] > 0.99f && Math.abs(mean[1] - 0.502f) < 0.01f && mean[2] < 0.01f && mean[3] == 0.5f, "mean color");

        Path folder = Files.createDirectories(Path.of(args[0]));
        Land.Generator generator = (x, z) -> {
            made++;
            return CompletableFuture.supplyAsync(() -> hills(x, z));
        };
        Land land = new Land(folder, generator, () -> room);
        land.listen();
        check(land.asked() == 0 && !land.work(), "nothing without a wish");
        ask(folder, 4, 4, 12, 7);
        land.listen();
        room--;
        check(!land.work() && land.isCramped() && made == 0, "nothing on a disk that is nearly full");
        room++;
        check(land.asked() == 7 && land.work() && !land.isCramped(), "the first area");
        check(files(folder).equals(Set.of("v0.0.0.bin")), "the nearest first");
        int first = made;
        check(first == 96, "with the chunks around it, but not the corners: " + first);
        check(land.work() && made - first < 96, "what is known is not made again: " + (made - first));
        while (land.work()) { }
        String[] progress = Files.readString(folder.resolve("progress.txt")).trim().split(" ");
        check(progress[0].equals(progress[1]) && files(folder).size() == Integer.parseInt(progress[0]), "all of it");

        // The player clears the terrain just after it began: the same areas are made again.
        Path cleared = Files.createDirectories(folder.resolve("cleared"));
        Land twice = new Land(cleared, generator, () -> room);
        ask(cleared, 4, 4, 12, 1);
        twice.listen();
        check(twice.work(), "an area to clear");
        Files.delete(cleared.resolve("done.txt"));
        Files.delete(cleared.resolve("v0.0.0.bin"));
        ask(cleared, 4, 4, 12, 2);
        twice.listen();
        check(twice.work() && files(cleared).equals(Set.of("v0.0.0.bin")), "the same area again");

        // Another session goes on where this one ended, and a wish for nothing ends it.
        int already = made;
        Land later = new Land(folder, generator, () -> room);
        ask(folder, 4, 4, 12, 8);
        later.listen();
        check(!later.work() && made == already, "nothing twice");
        ask(folder, 4, 4, 0, 9);
        later.listen();
        check(later.asked() == 0, "no longer");

        // What an earlier version made is made again.
        List<String> list = Files.readAllLines(folder.resolve("done.txt"));
        Files.write(folder.resolve("done.txt"), list.subList(1, list.size()));
        ask(folder, 4, 4, 12, 9);
        later.listen();
        check(!Files.exists(folder.resolve("done.txt")) && later.asked() == 9, "an earlier look");
        ask(folder, 4, 4, 0, 9);
        later.listen();
        Files.write(folder.resolve("done.txt"), list);

        // It waits while nobody takes the files.
        ask(folder, 4, 4, 100, 10);
        later.listen();
        for (int i = 0; i < 40; i++) later.work();
        check(files(folder).size() == 16, "waits: " + files(folder).size());
        for (String name : List.copyOf(files(folder))) {
            if (!Files.readAllLines(folder.resolve("done.txt")).subList(1, 1 + Integer.parseInt(progress[0])).contains(name.substring(3, name.length() - 4).replace('.', ' '))) {
                Files.delete(folder.resolve(name)); // tests/ahead.sh takes those of the first wish
            }
        }
        System.out.println("PASS: land ahead, " + made + " chunks made");
        System.exit(0);
    }
}
