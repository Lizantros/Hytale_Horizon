package com.hypixel.hytale.logger;

import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.logging.Level;

public class HytaleLogger {
    public final List<String> lines = new CopyOnWriteArrayList<>();
    public interface Api extends com.google.common.flogger.LoggingApi { }
    public Api at(Level level) {
        return new Api() {
            @Override public void log(String text) { lines.add(level + " " + text); }
            @Override public void log(String text, Object value) { log(text.formatted(value)); }
        };
    }
}
