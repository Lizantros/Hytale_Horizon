package com.hypixel.hytale.server.core.work;

public abstract class WorkItem<T> {
    public final void setPriority(WorkBand band, float cost) { throw new UnsupportedOperationException(); }
    public final void cancel() { throw new UnsupportedOperationException(); }
}
