package com.hypixel.hytale.server.core.work;

public class WorkItem<T> {
    final T result;
    public WorkItem(T result) { this.result = result; }
    public final void setPriority(WorkBand band, float cost) { }
}
