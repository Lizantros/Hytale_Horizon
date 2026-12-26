package com.hypixel.hytale.component;

public class Store {
    /** Like that of the game, for the thread of the world alone. */
    public Component getComponent(Ref ref, ComponentType type) {
        if (!Thread.currentThread().getName().equals("world")) throw new IllegalStateException("another thread");
        return new com.hypixel.hytale.server.core.universe.world.chunk.section.EnvironmentSection();
    }
}
