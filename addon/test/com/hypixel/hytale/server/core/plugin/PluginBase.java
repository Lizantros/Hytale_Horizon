package com.hypixel.hytale.server.core.plugin;

import com.hypixel.hytale.event.EventRegistry;
import com.hypixel.hytale.logger.HytaleLogger;
import com.hypixel.hytale.server.core.work.WorkScope;
import java.nio.file.Path;

public abstract class PluginBase {
    public static Path folder;
    private final HytaleLogger logger = new HytaleLogger();
    protected void setup() { }
    protected void start() { }
    protected void shutdown() { }
    public EventRegistry getEventRegistry() { return new EventRegistry(); }
    public Path getDataDirectory() { return folder; }
    public HytaleLogger getLogger() { return logger; }
    public WorkScope getWorkScope() { return new WorkScope(); }
}
