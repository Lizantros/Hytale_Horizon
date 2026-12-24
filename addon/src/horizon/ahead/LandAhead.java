package horizon.ahead;

import com.hypixel.hytale.math.util.ChunkUtil;
import com.hypixel.hytale.protocol.packets.serveraccess.Access;
import com.hypixel.hytale.server.core.Constants;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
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
 * looked at: no chunk of the world is loaded, changed or saved.
 */
public final class LandAhead extends JavaPlugin {
    private static final int FAILURES = 5; // in a row, after which it gives up
    private volatile boolean stops, shared;
    private Thread worker;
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
            e -> shared |= e.getAccess() != Access.Private);
        worker = new Thread(this::run, "Horizon land ahead");
        worker.setDaemon(true);
        worker.setPriority(Thread.MIN_PRIORITY);
        worker.start();
    }

    @Override
    protected void shutdown() {
        stops = true;
        if (worker != null) {
            worker.interrupt();
        }
    }

    /** Whether nobody else can see this world. Once that was not so, it stays so until the world is opened again. */
    private boolean isAlone() {
        SingleplayerModule solo = SingleplayerModule.get();
        shared |= solo == null || solo.getAccess() != Access.Private || solo.getRequestedAccess() != Access.Private;
        return !shared;
    }

    private void run() {
        Map<String, Land> lands = new HashMap<>();
        int failures = 0;
        while (!stops && failures < FAILURES) {
            try {
                boolean worked = false;
                if (SingleplayerModule.get() != null && isAlone()) {
                    Land land = wanted(lands);
                    worked = land != null && land.work();
                }
                failures = 0;
                if (!worked) {
                    Thread.sleep(1000);
                }
            } catch (InterruptedException e) {
                return;
            } catch (Throwable e) { // a later version of the game may lack what this needs: the world must go on
                failures++;
                getLogger().at(Level.WARNING).log("Land ahead: %s", e + (e.getCause() == null ? "" : ", " + e.getCause()));
            }
        }
        if (!stops) {
            getLogger().at(Level.WARNING).log("Land ahead has given up until the world is opened again");
        }
    }

    /** The world that Horizon asked for last: the one the player is in. */
    private Land wanted(Map<String, Land> lands) throws java.io.IOException {
        Land latest = null;
        for (World world : Universe.get().getWorlds().values()) {
            Path folder = getDataDirectory().resolve(world.getName());
            if (!world.isAlive() || !Files.isDirectory(folder)) {
                continue;
            }
            Land land = lands.computeIfAbsent(world.getName(), name -> new Land(folder, (x, z) -> make(world, x, z)));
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
