package horizon.ahead;

import com.hypixel.hytale.math.util.ChunkUtil;
import com.hypixel.hytale.server.core.Constants;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerRequestAccessEvent;
import com.hypixel.hytale.server.core.plugin.JavaPlugin;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.IWorldGen;
import com.hypixel.hytale.server.core.work.WorkBand;
import com.hypixel.hytale.server.core.work.WorkItem;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.HashMap;
import java.util.Map;
import java.util.concurrent.CompletableFuture;
import java.util.logging.Level;

/**
 * Makes land ahead of the player for Hytale Horizon, out of the seed of their own solo world. It does nothing until
 * Horizon asks, nothing on a server, and nothing once the world is open to other players. The land is only made to be
 * looked at: no chunk of the world is loaded, changed or saved. Whereabouts tells other mods which biome that is.
 */
public final class LandAhead extends JavaPlugin {
    private static final int FAILURES = 5; // in a row, after which it gives up
    private volatile boolean stops, told, toldRoom;
    private final Privacy privacy = new Privacy();
    private Thread worker, teller;
    private Whereabouts whereabouts;
    private final Looks looks = new Looks();

    public LandAhead(JavaPluginInit init) {
        super(init);
    }

    @Override
    protected void start() {
        if (!Constants.SINGLEPLAYER) {
            getLogger().at(Level.INFO).log("Land ahead is for solo worlds alone, and does nothing here");
            return;
        }
        getEventRegistry().<SingleplayerRequestAccessEvent>registerGlobal(SingleplayerRequestAccessEvent.class,
            e -> privacy.note(e.getAccess()));
        whereabouts = new Whereabouts(getDataDirectory());
        worker = begin(this::run, "Horizon land ahead");
        teller = begin(this::tell, "Horizon whereabouts"); // not the same: one area of land takes a while
        getLogger().at(Level.INFO).log("Land ahead waits for what Horizon asks");
    }

    private static Thread begin(Runnable what, String name) {
        Thread thread = new Thread(what, name);
        thread.setDaemon(true);
        thread.setPriority(Thread.MIN_PRIORITY);
        thread.start();
        return thread;
    }

    @Override
    protected void shutdown() {
        stops = true;
        if (worker != null) {
            worker.interrupt();
            teller.interrupt();
            whereabouts.end();
        }
    }

    private synchronized boolean isAlone() {
        boolean alone = privacy.isAlone();
        if (privacy.whyShared() != null && !told) {
            told = true;
            getLogger().at(Level.INFO).log("Land ahead stops in this world: %s", privacy.whyShared());
        }
        return alone;
    }

    /** Until others may join, which ends it for good. */
    private void tell() {
        int failures = 0;
        while (!stops && failures < FAILURES && privacy.whyShared() == null) {
            try {
                if (isAlone()) {
                    whereabouts.tell();
                }
                failures = 0;
            } catch (InterruptedException e) {
                return;
            } catch (Throwable e) {
                if (stops) {
                    return;
                }
                failures++;
                getLogger().at(Level.WARNING).log("Whereabouts: %s", describe(e));
            }
            try {
                Thread.sleep(1000);
            } catch (InterruptedException e) {
                return;
            }
        }
        whereabouts.end();
    }

    private void run() {
        Map<String, Land> lands = new HashMap<>();
        int failures = 0;
        while (!stops && failures < FAILURES) {
            long pause = 0;
            try {
                boolean worked = false;
                if (isAlone()) {
                    Land land = wanted(lands);
                    worked = land != null && land.work();
                    if (land != null && land.isCramped() && !toldRoom) {
                        toldRoom = true;
                        getLogger().at(Level.WARNING).log("Land ahead waits: the disk has less than %s GB left", Land.SPARE >> 30);
                    }
                }
                failures = 0;
                pause = worked ? 0 : 1000;
            } catch (InterruptedException e) {
                return;
            } catch (Throwable e) { // a later version of the game may lack what this needs: the world must go on
                if (stops) {
                    return; // the server takes no more work while it closes
                }
                failures++;
                pause = 2000L * failures; // or the world is not ready yet
                getLogger().at(Level.WARNING).log("Land ahead: %s", describe(e));
            }
            try {
                Thread.sleep(pause);
            } catch (InterruptedException e) {
                return;
            }
        }
        if (!stops) {
            getLogger().at(Level.WARNING).log("Land ahead has given up until the world is opened again");
        }
    }

    /** What went wrong, and the nearest places, for the log. */
    private static String describe(Throwable e) {
        StringBuilder text = new StringBuilder();
        for (Throwable t = e; t != null; t = t.getCause()) {
            text.append(text.isEmpty() ? "" : ", because of ").append(t);
            StackTraceElement[] at = t.getStackTrace();
            for (int i = 0; i < Math.min(at.length, 4); i++) {
                text.append(" < ").append(at[i]);
            }
        }
        return text.toString();
    }

    /** The world that Horizon asked for last: the one the player is in. */
    private Land wanted(Map<String, Land> lands) throws java.io.IOException {
        Land latest = null;
        for (World world : Universe.get().getWorlds().values()) {
            Path folder = getDataDirectory().resolve(world.getName());
            if (!world.isAlive() || !Files.isDirectory(folder)) {
                continue;
            }
            Land land = lands.computeIfAbsent(world.getName(), name -> new Land(folder, (x, z) -> make(world, x, z),
                () -> Files.getFileStore(folder).getUsableSpace()));
            land.listen();
            if (land.asked() > (latest == null ? 0 : latest.asked())) {
                latest = land;
            }
        }
        return latest;
    }

    private CompletableFuture<Column> make(World world, int x, int z) {
        IWorldGen generator = world.getChunkStore().getGenerator();
        if (generator == null || !world.isAlive() || !isAlone()) {
            return null;
        }
        WorkItem<GeneratedChunk> item = generator.generate((int) world.getWorldConfig().getSeed(), ChunkUtil.indexChunk(x, z), x, z);
        item.setPriority(WorkBand.LOW, 1);
        return getWorkScope().submit(item).thenApply(chunk -> chunk == null ? null : new GameColumn(chunk, looks));
    }
}
