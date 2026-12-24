package com.hypixel.hytale.server.core.io;

import com.hypixel.hytale.protocol.io.ServerListener;
import java.net.InetSocketAddress;
import java.util.List;

public class ServerManager {
    private static final ServerManager ONLY = new ServerManager();
    private volatile List<ServerListener> listeners = List.of();
    public static ServerManager get() { return ONLY; }
    public List<ServerListener> getListeners() { return listeners; }
    public void listen(String address) { listeners = address == null ? List.of() : List.of(() -> new InetSocketAddress(address, 5520)); }
}
