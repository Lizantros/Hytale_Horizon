package horizon.ahead;

import java.io.IOException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/** The land of one world: makes the areas that Horizon asks for, the nearest first. */
final class Land {
    /** Lets the generator of the world work out a chunk. Null when it has none, or gives it up. */
    interface Generator {
        CompletableFuture<Column> make(int x, int z);
    }

    /** How many bytes the disk still has. */
    interface Room {
        long left() throws IOException;
    }

    private static final int SIDE = AreaFile.SIDE, RING = SIDE + 2;
    private static final int AT_ONCE = 2;  // chunks, so that the game keeps the processor
    private static final int KNOWN = 160;   // chunks kept in memory
    private static final int WAITING = 16; // files that Horizon has not taken yet
    /** What land ahead leaves free on the disk: a full circle of it takes about two gigabytes. */
    static final long SPARE = 5L << 30;
    private static final long SLOW = 60;   // seconds for one chunk
    /** The first line of the list of what was made. Another number when land comes to look different: all is made again. */
    private static final String LOOK = "look 2";

    private record Area(int x, int z) { }

    private final Path folder;
    private final Generator generator;
    private final Room room;
    private boolean cramped;
    private Wish wish = Wish.NONE;
    private final Set<Area> done = new HashSet<>();
    private List<Area> left = new ArrayList<>(); // the nearest last
    private int all;
    private final Map<Area, Surface> known = new LinkedHashMap<>(); // chunks around areas that are done, the oldest first

    Land(Path folder, Generator generator, Room room) {
        this.folder = folder;
        this.generator = generator;
        this.room = room;
    }

    long asked() {
        return wish.radius() > 0 ? wish.number() : 0;
    }

    /** Looks whether there is something new to do. */
    void listen() throws IOException {
        Wish now = Wish.read(folder);
        if (now.equals(wish)) {
            return;
        }
        wish = now;
        Set<Area> before = new HashSet<>(done);
        done.clear();
        Path list = folder.resolve("done.txt");
        if (Files.exists(list)) {
            List<String> lines = Files.readAllLines(list);
            if (!lines.isEmpty() && lines.getFirst().equals(LOOK)) {
                for (String line : lines.subList(1, lines.size())) {
                    String[] word = line.split(" ");
                    if (word.length == 2) {
                        done.add(new Area(Integer.parseInt(word[0]), Integer.parseInt(word[1])));
                    }
                }
            } else {
                Files.delete(list);
            }
        }
        // What is made again needs its chunks anew: those kept from before are finished, and only good beside others.
        if (!done.containsAll(before)) {
            known.clear();
        }
        plan();
    }

    private double distance(Area a) {
        return Math.hypot(a.x * SIDE + SIDE / 2.0 - wish.x(), a.z * SIDE + SIDE / 2.0 - wish.z());
    }

    private void plan() throws IOException {
        List<Area> areas = new ArrayList<>();
        int radius = wish.radius();
        for (int z = Math.floorDiv(wish.z() - radius, SIDE); radius > 0 && z <= Math.floorDiv(wish.z() + radius, SIDE); z++) {
            for (int x = Math.floorDiv(wish.x() - radius, SIDE); x <= Math.floorDiv(wish.x() + radius, SIDE); x++) {
                Area a = new Area(x, z);
                if (distance(a) <= Math.max(radius, SIDE)) {
                    areas.add(a);
                }
            }
        }
        all = areas.size();
        areas.removeAll(done);
        areas.sort(Comparator.comparingDouble(this::distance).reversed());
        left = areas;
        if (all > 0) {
            tell();
        }
    }

    private void tell() throws IOException {
        Files.writeString(folder.resolve("progress.txt"), (all - left.size()) + " " + all + "\n");
    }

    private boolean isFull() throws IOException {
        int waiting = 0;
        try (DirectoryStream<Path> files = Files.newDirectoryStream(folder, "v0.*.bin")) {
            for (Path ignored : files) {
                waiting++;
            }
        }
        return waiting >= WAITING;
    }

    /** Whether it waits because the disk is nearly full. */
    boolean isCramped() {
        return cramped;
    }

    /** Makes one area. Returns whether it did: there may be nothing to do, or Horizon may be busy or gone. */
    boolean work() throws IOException, InterruptedException {
        if (left.isEmpty() || isFull()) {
            return false;
        }
        cramped = room.left() < SPARE;
        if (cramped) {
            return false;
        }
        Area area = left.getLast();
        Surface[] ring = new Surface[RING * RING];
        List<CompletableFuture<Void>> running = new ArrayList<>();
        for (int i = 0; i < ring.length; i++) {
            int at = i, x = area.x * SIDE - 1 + i % RING, z = area.z * SIDE - 1 + i / RING;
            boolean corner = (i % RING) % (RING - 1) == 0 && (i / RING) % (RING - 1) == 0; // nothing looks at these
            Surface before = corner ? null : known.remove(new Area(x, z));
            if (corner || before != null) {
                ring[at] = before;
                continue;
            }
            CompletableFuture<Column> column = generator.make(x, z);
            if (column == null) {
                return false;
            }
            running.add(column.thenAccept(made -> ring[at] = made == null ? null : new Surface(made)));
            if (running.size() >= AT_ONCE) {
                await(running.removeFirst());
            }
        }
        for (CompletableFuture<Void> r : running) {
            await(r);
        }
        Surface[] chunk = new Surface[SIDE * SIDE];
        for (int i = 0; i < chunk.length; i++) {
            int at = (i % SIDE + 1) + (i / SIDE + 1) * RING;
            Surface[] all = {ring[at], ring[at - 1], ring[at + 1], ring[at - RING], ring[at + RING]};
            for (Surface s : all) {
                if (s == null) {
                    throw new IOException("the generator left out a chunk");
                }
            }
            all[0].close(all[1], all[2], all[3], all[4]);
            chunk[i] = all[0];
        }
        AreaFile.write(folder, area.x, area.z, chunk);
        left.removeLast();
        done.add(area);
        Path list = folder.resolve("done.txt");
        String first = Files.exists(list) ? "" : LOOK + "\n";
        Files.writeString(list, first + area.x + " " + area.z + "\n", StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        tell();
        keep(area, ring);
        return true;
    }

    /** The areas beside this one need its edge, and the chunks around it. */
    private void keep(Area area, Surface[] ring) {
        for (int i = 0; i < ring.length; i++) {
            int x = i % RING, z = i / RING;
            boolean outside = x == 0 || z == 0 || x == RING - 1 || z == RING - 1;
            if (ring[i] == null) {
                continue;
            }
            if (!outside) {
                ring[i].forget();
            }
            if (outside || x == 1 || z == 1 || x == RING - 2 || z == RING - 2) {
                known.put(new Area(area.x * SIDE - 1 + x, area.z * SIDE - 1 + z), ring[i]);
            }
        }
        for (Iterator<Area> it = known.keySet().iterator(); known.size() > KNOWN && it.hasNext();) {
            it.next();
            it.remove();
        }
    }

    private static void await(CompletableFuture<Void> what) throws IOException, InterruptedException {
        try {
            what.get(SLOW, TimeUnit.SECONDS);
        } catch (ExecutionException e) {
            throw new IOException("the generator failed", e.getCause());
        } catch (TimeoutException e) {
            throw new IOException("the generator took too long", e);
        }
    }
}
