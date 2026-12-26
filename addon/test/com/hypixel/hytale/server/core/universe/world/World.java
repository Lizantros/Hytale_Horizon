package com.hypixel.hytale.server.core.universe.world;

import com.hypixel.hytale.server.core.universe.world.storage.ChunkStore;

public class World {
    public final java.util.List<com.hypixel.hytale.server.core.universe.PlayerRef> here = new java.util.concurrent.CopyOnWriteArrayList<>();
    public volatile boolean paused;
    private final java.util.Queue<Runnable> tasks = new java.util.concurrent.ConcurrentLinkedQueue<>();
    public World() {
        Thread own = new Thread(() -> {
            while (true) {
                Runnable task = paused ? null : tasks.poll();
                if (task != null) task.run();
                else java.util.concurrent.locks.LockSupport.parkNanos(1_000_000);
            }
        }, "world");
        own.setDaemon(true);
        own.start();
    }
    public java.util.Collection<com.hypixel.hytale.server.core.universe.PlayerRef> getPlayerRefs() { return here; }
    public void execute(Runnable task) { tasks.add(task); }
    public String getName() { return "default"; }
    public WorldConfig getWorldConfig() { return new WorldConfig(); }
    public ChunkStore getChunkStore() { return new ChunkStore(); }
    public boolean isAlive() { return true; }
}
