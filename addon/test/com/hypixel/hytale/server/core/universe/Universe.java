package com.hypixel.hytale.server.core.universe;

import com.hypixel.hytale.server.core.universe.world.World;
import java.util.Map;

public class Universe {
    private static final Universe ONLY = new Universe();
    private final Map<String, World> worlds = Map.of("default", new World());
    public static Universe get() { return ONLY; }
    public volatile int players = 1;
    public int getPlayerCount() { return players; }
    public Map<String, World> getWorlds() { return worlds; }
}
