package com.hypixel.hytale.server.core.work;

import java.util.concurrent.CompletableFuture;

public final class WorkScope {
    public <T> CompletableFuture<T> submit(WorkItem<T> item) { return CompletableFuture.completedFuture(item.result); }
}
