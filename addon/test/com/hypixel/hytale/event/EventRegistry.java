package com.hypixel.hytale.event;

import java.util.function.Consumer;

public class EventRegistry {
    public <T> EventRegistration registerGlobal(Class<? super T> event, Consumer<T> does) { return new EventRegistration(); }
}
