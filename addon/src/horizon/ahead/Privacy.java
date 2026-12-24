package horizon.ahead;

import com.hypixel.hytale.protocol.io.ServerListener;
import com.hypixel.hytale.protocol.packets.serveraccess.Access;
import com.hypixel.hytale.server.core.io.ServerManager;
import com.hypixel.hytale.server.core.modules.singleplayer.SingleplayerModule;
import com.hypixel.hytale.server.core.universe.Universe;
import java.net.InetSocketAddress;
import java.util.List;

/** Whether the player is alone in their world. Once others could join it, it counts as shared until it is opened again. */
final class Privacy {
    private volatile String shared; // why, or null

    /** The game leaves the access null until the player changes who may join: nobody can until then. */
    void note(Access access) {
        if (access != null && access != Access.Private) {
            share("it is open to others: " + access);
        }
    }

    private void share(String why) {
        if (shared == null) {
            shared = why;
        }
    }

    /** Why the world is not the player's alone, or null. */
    String whyShared() {
        return shared;
    }

    /** False as well while the server is still starting. */
    boolean isAlone() {
        SingleplayerModule solo = SingleplayerModule.get();
        ServerManager server = ServerManager.get();
        Universe universe = Universe.get();
        if (solo == null || server == null || universe == null) {
            return false;
        }
        note(solo.getAccess());
        note(solo.getRequestedAccess());
        List<ServerListener> doors = server.getListeners();
        for (ServerListener door : doors) {
            if (door.localAddress() instanceof InetSocketAddress at && (at.isUnresolved() || !at.getAddress().isLoopbackAddress())) {
                share("other computers can reach it");
            }
        }
        if (universe.getPlayerCount() > 1) {
            share("there are other players");
        }
        return shared == null && !doors.isEmpty();
    }
}
