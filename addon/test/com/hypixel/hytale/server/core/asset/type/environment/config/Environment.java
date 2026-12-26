package com.hypixel.hytale.server.core.asset.type.environment.config;

public class Environment implements com.hypixel.hytale.assetstore.map.JsonAssetWithMap {
    private final String id;
    public Environment(String id) { this.id = id; }
    public static com.hypixel.hytale.assetstore.map.IndexedLookupTableAssetMap getAssetMap() { return new com.hypixel.hytale.assetstore.map.IndexedLookupTableAssetMap(); }
    public String getId() { return id; }
    public com.hypixel.hytale.protocol.Color getWaterTint() { return null; }
}
