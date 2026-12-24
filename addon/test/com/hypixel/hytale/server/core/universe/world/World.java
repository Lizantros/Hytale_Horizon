package com.hypixel.hytale.server.core.universe.world;

import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;

public class World {
    public String getName() { return "default"; }
    public WorldConfig getWorldConfig() { return new WorldConfig(); }
    public ChunkStore getChunkStore() { return new ChunkStore(); }
    public boolean isAlive() { return true; }
}
