package horizon.ahead;

import com.hypixel.hytale.protocol.packets.serveraccess.Access;
import com.hypixel.hytale.server.core.io.ServerManager;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.plugin.PluginBase;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedBlockChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunk;
import java.nio.file.Files;
import java.nio.file.Path;

/** The whole add-on in a stand-in for the game: it works in a world of one player, and ends once others may join. */
public final class AddonTest {
    private static LandAhead open(Path world, Access access, String address, int players, int number) throws Exception {
        ServerManager.get().listen(address);
        Universe.get().players = players;
        SingleplayerModule.ONLY.access = access;
        SingleplayerModule.ONLY.requested = null;
        Files.writeString(world.resolve("request.txt"), "1 4 4 128 " + number + "\n");
        ChunkStore.MADE.set(0);
        LandAhead addon = new LandAhead(new JavaPluginInit());
        addon.start();
        return addon;
    }

    private static void check(boolean fine, LandAhead addon, String what) {
        if (!fine) {
            throw new AssertionError(what + "; its log: " + addon.getLogger().lines);
        }
    }

    private static void refuses(LandAhead addon, String where) throws Exception {
        Thread.sleep(300);
        check(ChunkStore.MADE.get() == 0 && addon.getLogger().lines.toString().contains("stops"), addon, "nothing in " + where);
        addon.shutdown();
    }

    public static void main(String[] args) throws Exception {
        PluginBase.folder = Path.of(args[0]);
        Path world = Files.createDirectories(PluginBase.folder.resolve("default"));

        GameColumn column = new GameColumn(new GeneratedChunk(), new Looks());
        for (int y = 0; y < Column.HEIGHT; y++) {
            if (column.empty(y) != (y >= GeneratedBlockChunk.TOP)) throw new AssertionError("the section of height " + y);
        }

        LandAhead addon = open(world, null, null, 0, 1); // as the game opens a solo world
        Thread.sleep(300);
        check(ChunkStore.MADE.get() == 0, addon, "not before the server is there");
        ServerManager.get().listen("127.0.0.1");
        Universe.get().players = 1;
        for (int i = 0; i < 100 && !Files.exists(world.resolve("done.txt")); i++) Thread.sleep(100);
        check(Files.exists(world.resolve("done.txt")) && Files.exists(world.resolve("v0.0.0.bin")), addon, "land in a solo world");
        SingleplayerModule.ONLY.requested = Access.Friend;
        Thread.sleep(1500);
        int made = ChunkStore.MADE.get();
        SingleplayerModule.ONLY.requested = Access.Private;
        try (var files = Files.newDirectoryStream(world, "v0.*")) {
            for (Path file : files) Files.delete(file); // there is room for more
        }
        Thread.sleep(1500);
        check(ChunkStore.MADE.get() == made, addon, "nothing more once it was open, even if it is closed again");
        check(addon.getLogger().lines.toString().contains("stops"), addon, "it says why");
        addon.shutdown();

        for (Access access : new Access[] {Access.LAN, Access.Friend, Access.Open}) {
            refuses(open(world, access, "127.0.0.1", 1, 2), "a world open to " + access);
        }
        refuses(open(world, null, "0.0.0.0", 1, 3), "a world that other computers reach");
        refuses(open(world, null, "::1", 2, 4), "a world with another player");
        System.out.println("PASS: the add-on in a solo world");
        System.exit(0);
    }
}
