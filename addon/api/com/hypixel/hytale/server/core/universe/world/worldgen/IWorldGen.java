package com.hypixel.hytale.server.core.universe.world.worldgen;

public interface IWorldGen {
    com.hypixel.hytale.server.core.work.WorkItem<GeneratedChunk> generate(int seed, long index, int x, int z);
}
