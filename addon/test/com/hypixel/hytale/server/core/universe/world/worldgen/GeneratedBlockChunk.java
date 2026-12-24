package com.hypixel.hytale.server.core.universe.world.worldgen;

/** Something in the lowest sections alone. */
public class GeneratedBlockChunk {
    public static final int TOP = 96;
    public int getTint(int x, int z) { return 0; }
    public int getEnvironment(int x, int y, int z) { return 0; }
    public GeneratedChunkSection getSection(int y) { return y / 32 < TOP / 32 ? new GeneratedChunkSection() : null; }
}
