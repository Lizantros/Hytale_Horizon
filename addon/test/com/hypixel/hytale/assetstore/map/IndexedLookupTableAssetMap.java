package com.hypixel.hytale.assetstore.map;

public class IndexedLookupTableAssetMap {
    public JsonAssetWithMap getAsset(int index) {
        return new com.hypixel.hytale.server.core.asset.type.environment.config.Environment("Env_Zone" + index + "_Swamps");
    }
}
