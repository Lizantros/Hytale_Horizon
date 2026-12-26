package com.hypixel.hytale.server.core.universe.world.storage;

public class ChunkGrid {
    public static final java.util.List<String> ASKED = new java.util.concurrent.CopyOnWriteArrayList<>();
    public static volatile boolean loaded = true;
    public com.hypixel.hytale.component.Ref getChunkSectionReferenceAtBlock(int x, int y, int z) {
        ASKED.add(x + " " + y + " " + z);
        return loaded ? new com.hypixel.hytale.component.Ref() : null;
    }
    public com.hypixel.hytale.component.Store getStore() { return new com.hypixel.hytale.component.Store(); }
}
