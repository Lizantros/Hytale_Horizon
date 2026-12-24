package horizon.ahead;

import com.hypixel.hytale.protocol.packets.serveraccess.Access;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.plugin.PluginBase;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import java.nio.file.Files;
import java.nio.file.Path;

/** The whole add-on in a stand-in for the game: it works in a world of one player, and ends once others may join. */
public final class AddonTest {
    private static LandAhead open(Path world, Access access, int number) throws Exception {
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

    public static void main(String[] args) throws Exception {
        PluginBase.folder = Path.of(args[0]);
        Path world = Files.createDirectories(PluginBase.folder.resolve("default"));

        LandAhead addon = open(world, null, 1); // as the game opens a solo world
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
            addon = open(world, access, 2);
            Thread.sleep(300);
            check(ChunkStore.MADE.get() == 0, addon, "nothing in a world open to " + access);
            addon.shutdown();
        }
        System.out.println("PASS: the add-on in a solo world");
        System.exit(0);
    }
}
