package com.hypixel.hytale.server.core.plugin;

public abstract class PluginBase {
    protected void setup() {}
    protected void start() {}
    protected void shutdown() {}
    public com.hypixel.hytale.event.EventRegistry getEventRegistry() { throw new UnsupportedOperationException(); }
    public java.nio.file.Path getDataDirectory() { throw new UnsupportedOperationException(); }
    public com.hypixel.hytale.logger.HytaleLogger getLogger() { throw new UnsupportedOperationException(); }
    public com.hypixel.hytale.server.core.work.WorkScope getWorkScope() { throw new UnsupportedOperationException(); }
}
