package com.hypixel.hytale.server.core.universe.world.storage;

import com.hypixel.hytale.server.core.universe.world.WorldConfig;
import com.hypixel.hytale.server.core.universe.world.worldgen.GeneratedChunk;
import com.hypixel.hytale.server.core.universe.world.worldgen.IWorldGen;
import com.hypixel.hytale.server.core.work.WorkItem;
import java.util.concurrent.atomic.AtomicInteger;

/** With a generator of nothing but air. */
public class ChunkStore extends ChunkGrid {
    public static final AtomicInteger MADE = new AtomicInteger();
    public IWorldGen getGenerator() {
        return (seed, index, x, z) -> {
            if (seed != WorldConfig.SEED) throw new AssertionError("another seed: " + seed);
            MADE.incrementAndGet();
            return new WorkItem<>(new GeneratedChunk());
        };
    }
}
