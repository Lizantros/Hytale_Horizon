package com.hypixel.hytale.server.core.modules.singleplayer;

import com.hypixel.hytale.protocol.packets.serveraccess.Access;

/** As in the game: both are null until the player changes who may join. */
public class SingleplayerModule {
    public static final SingleplayerModule ONLY = new SingleplayerModule();
    public volatile Access access, requested;
    public static SingleplayerModule get() { return ONLY; }
    public Access getAccess() { return access; }
    public Access getRequestedAccess() { return requested; }
}
