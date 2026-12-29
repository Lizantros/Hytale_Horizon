package horizon.ahead;

import com.hypixel.hytale.protocol.packets.serveraccess.Access;
import com.hypixel.hytale.server.core.io.ServerManager;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.plugin.JavaPluginInit;
import com.hypixel.hytale.server.core.plugin.PluginBase;
import com.hypixel.hytale.server.core.universe.PlayerRef;
import com.hypixel.hytale.server.core.universe.Universe;
import com.hypixel.hytale.server.core.universe.world.World;
import com.hypixel.hytale.server.core.universe.world.chunk.section.EnvironmentSection;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkGrid;
import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedBlockChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunk;
import java.nio.file.Files;
import java.nio.file.Path;
import org.joml.Vector3d;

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

    /** The first words of land.txt after a while, "" without it, and never an old one. */
    private static String told(Path world) throws Exception {
        Thread.sleep(2200);
        if (!Files.exists(world.resolve("land.txt"))) return "";
        String line = Files.readString(world.resolve("land.txt"));
        int last = line.lastIndexOf(' ');
        if (Math.abs(System.currentTimeMillis() / 1000 - Long.parseLong(line.substring(last + 1).trim())) > 2) throw new AssertionError("old: " + line);
        return line.substring(0, last);
    }

    private static void whereabouts(Path folder, LandAhead addon) throws Exception {
        World world = Universe.get().getWorlds().get("default");
        PlayerRef player = new PlayerRef();
        check(told(folder).isEmpty(), addon, "nobody is there yet");
        world.here.add(player);
        check(told(folder).equals("Env_Zone3_Swamps -40.0 97.5 1720.3"), addon, "the place of the player: " + told(folder));
        check(ChunkGrid.ASKED.getLast().equals("-41 97 1720"), addon, "the block they are in");
        ChunkGrid.loaded = false;
        player.transform.position = new Vector3d(1, 500, 2);
        check(told(folder).startsWith("Env_Zone3_Swamps -40.0"), addon, "the last place until the land is loaded");
        ChunkGrid.loaded = true;
        EnvironmentSection.here = 0;
        check(told(folder).equals("- 1.0 500.0 2.0"), addon, "a place without an environment, high above the land");
        world.paused = true;
        EnvironmentSection.here = 4;
        check(told(folder).equals("- 1.0 500.0 2.0"), addon, "the same in a pause");
        world.paused = false;
        check(told(folder).startsWith("Env_Zone4_Swamps"), addon, "and it goes on");
        world.here.clear();
        check(told(folder).isEmpty(), addon, "the player has left");
        world.here.add(player);
        check(!told(folder).isEmpty(), addon, "and is back");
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
        whereabouts(world, addon);
        SingleplayerModule.ONLY.requested = Access.Friend;
        for (int i = 0; i < 50 && Files.exists(world.resolve("land.txt")); i++) Thread.sleep(100); // it looks once a second
        check(!Files.exists(world.resolve("land.txt")), addon, "no whereabouts once others may join");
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
