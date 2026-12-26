package horizon.ahead;

import com.hypixel.hytale.component.Ref;
import com.hypixel.hytale.server.core.asset.type.environment.config.Environment;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.chunk.section.EnvironmentSection;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import java.io.IOException;
import java.nio.file.AccessDeniedException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.util.Iterator;
import java.util.Locale;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;
import org.joml.Vector3d;

/**
 * Tells mods on the player's own computer, such as Mizue, which biome of a solo world the player is in: the name of its
 * environment, x, y, z and the seconds since 1970, as one line of land.txt in the folder of that world. The file goes
 * when the player leaves the world. There is only one player, see Privacy.
 */
final class Whereabouts {
    private static final String FILE = "land.txt", NOWHERE = "-"; // a place without an environment
    private static final int UNKNOWN = 0;
    private static final long WAIT = 500; // milliseconds for the thread of the world, which stands still in a pause

    private final Path folder;
    private World world;                    // where the player was last
    private Path file;                      // written there, or null
    private CompletableFuture<String> asked; // what the thread of the world has not answered yet
    private String place;                   // the last answer
    private boolean over;

    Whereabouts(Path folder) {
        this.folder = folder;
    }

    /** Writes where the player is now. For one thread, about once a second. */
    void tell() throws IOException, InterruptedException {
        World now = null;
        PlayerRef player = null;
        for (World w : Universe.get().getWorlds().values()) {
            Iterator<PlayerRef> players = w.isAlive() ? w.getPlayerRefs().iterator() : null;
            if (players != null && players.hasNext()) {
                now = w;
                player = players.next();
            }
        }
        if (now != world) {
            forget();
            world = now;
        }
        if (now == null || !player.isValid()) {
            return;
        }
        if (asked == null) {
            asked = ask(now, player);
        }
        try {
            String answer = asked.get(WAIT, TimeUnit.MILLISECONDS);
            asked = null;
            place = answer != null ? answer : place;
        } catch (TimeoutException e) {
            // Nobody moves in a pause: the last place still holds.
        } catch (ExecutionException e) {
            asked = null;
            throw new IOException("the world does not tell its environment", e.getCause());
        }
        if (place != null) {
            write(folder.resolve(now.getName()), place + " " + System.currentTimeMillis() / 1000 + "\n");
        }
    }

    private static CompletableFuture<String> ask(World world, PlayerRef player) {
        CompletableFuture<String> answer = new CompletableFuture<>();
        world.execute(() -> {
            try {
                answer.complete(describe(world.getChunkStore(), player.getTransform().getPosition()));
            } catch (Throwable e) { // a later version of the game may lack what this needs: the world must go on
                answer.completeExceptionally(e);
            }
        });
        return answer;
    }

    /** Null while the land there is not loaded yet. */
    private static String describe(ChunkStore land, Vector3d at) {
        double px = at.x(), py = at.y(), pz = at.z();
        int x = (int) Math.floor(px), y = Math.clamp((long) Math.floor(py), 0, Column.HEIGHT - 1), z = (int) Math.floor(pz);
        Ref section = land.getChunkSectionReferenceAtBlock(x, y, z);
        if (section == null || !section.isValid()) {
            return null;
        }
        EnvironmentSection environments = (EnvironmentSection) land.getStore().getComponent(section, EnvironmentSection.getComponentType());
        if (environments == null) {
            return null;
        }
        int number = environments.get(x, y, z);
        Environment environment = number == UNKNOWN ? null : (Environment) Environment.getAssetMap().getAsset(number);
        String name = environment == null ? NOWHERE : environment.getId().replaceAll("\\s", "_");
        return String.format(Locale.ROOT, "%s %.1f %.1f %.1f", name, px, py, pz);
    }

    /** All at once, so that nobody ever reads half of it. */
    private synchronized void write(Path into, String line) throws IOException {
        if (over) {
            return;
        }
        Files.createDirectories(into);
        Path fresh = into.resolve(FILE + ".new");
        file = into.resolve(FILE);
        Files.writeString(fresh, line);
        try {
            Files.move(fresh, file, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } catch (AccessDeniedException e) {
            // On Windows, while somebody reads it. There is another one in a second.
        }
    }

    /** The player is not there any more, or not alone. */
    synchronized void forget() {
        if (file != null) {
            Path into = file.getParent();
            try {
                Files.deleteIfExists(into.resolve(FILE + ".new"));
                Files.deleteIfExists(file);
                try (var rest = Files.list(into)) {
                    if (rest.findAny().isEmpty()) {
                        Files.delete(into); // of a dungeon, which has another name each time
                    }
                }
            } catch (IOException e) {
                // It tells its age.
            }
        }
        file = null;
        world = null;
        asked = null;
        place = null;
    }

    /** The world closes. */
    synchronized void end() {
        over = true;
        forget();
    }
}
