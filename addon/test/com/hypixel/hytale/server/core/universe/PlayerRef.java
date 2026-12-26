package com.hypixel.hytale.server.core.universe;

public class PlayerRef {
    public final com.hypixel.hytale.math.vector.Transform transform = new com.hypixel.hytale.math.vector.Transform();
    public com.hypixel.hytale.math.vector.Transform getTransform() { return transform; }
    public boolean isValid() { return true; }
}
