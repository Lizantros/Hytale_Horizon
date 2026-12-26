package com.hypixel.hytale.server.core.universe.world.chunk.section;

public class EnvironmentSection implements com.hypixel.hytale.component.Component {
    public static volatile int here = 3;
    public static com.hypixel.hytale.component.ComponentType getComponentType() { return new com.hypixel.hytale.component.ComponentType(); }
    public int get(int x, int y, int z) { return here; }
}
