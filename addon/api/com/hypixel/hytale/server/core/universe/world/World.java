package com.hypixel.hytale.server.core.universe.world;

public class World {
    public String getName() { throw new UnsupportedOperationException(); }
    public WorldConfig getWorldConfig() { throw new UnsupportedOperationException(); }
    public com.hypixel.hytale.server.core.universe.world.storage.ChunkStore getChunkStore() { throw new UnsupportedOperationException(); }
    public java.util.Collection<com.hypixel.hytale.server.core.universe.PlayerRef> getPlayerRefs() { throw new UnsupportedOperationException(); }
    public void execute(Runnable task) { throw new UnsupportedOperationException(); }
    public boolean isAlive() { throw new UnsupportedOperationException(); }
}
