package org.minecraftmobilegpu.android;

import android.app.Activity;
import android.os.Handler;
import android.os.Looper;
import org.minecraftmobilegpu.android.auth.LauncherSession;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.concurrent.ArrayBlockingQueue;

/** Wi-Fi Direct Group Owner TCP server for one launcher sign-in session. */
public final class LauncherAccessory implements AutoCloseable {
    public static final int DEFAULT_PORT = 40613;

    public interface StatusListener {
        void onStatus(String status);
    }

    private final LauncherSession.Account account;
    private final Handler main = new Handler(Looper.getMainLooper());
    private WifiDirectGroup group;
    private ServerSocket server;
    private Thread acceptThread;
    private Link activeLink;
    private volatile boolean closed;

    public LauncherAccessory(LauncherSession.Account account) {
        this.account = account;
    }

    public void start(Activity activity, StatusListener listener) {
        close();
        closed = false;
        WifiDirectGroup g = new WifiDirectGroup(activity);
        group = g;
        listener.onStatus("Starting Wi-Fi Direct...");
        g.start(activity, new WifiDirectGroup.Listener() {
            @Override public void onReady(String ssid, String passphrase, String hostIp) {
                if (closed) return;
                try {
                    ServerSocket ss = new ServerSocket();
                    ss.setReuseAddress(true);
                    ss.bind(new InetSocketAddress(DEFAULT_PORT));
                    server = ss;
                    String lanIp = WifiDirectGroup.localLanIpv4();
                    String info = "Wi-Fi Direct ready\nSSID: " + ssid + "\nPassword: " + passphrase
                            + "\nHost: " + hostIp + ":" + DEFAULT_PORT
                            + (lanIp != null ? "\n(or same-LAN: --host " + lanIp + ":" + DEFAULT_PORT + ")" : "")
                            + "\n\nRun on PC:\nmobilegpu-viewer --login --wifi-ssid \"" + ssid
                            + "\" --wifi-pass \"" + passphrase + "\"";
                    listener.onStatus(info);
                    acceptThread = new Thread(() -> acceptLoop(ss, listener), "MobileGPU sign-in accept");
                    acceptThread.start();
                } catch (IOException e) {
                    listener.onStatus("Cannot start TCP server: " + e.getMessage());
                    close();
                }
            }
            @Override public void onError(String message) {
                if (!closed) listener.onStatus(message);
                close();
            }
        });
    }

    private void acceptLoop(ServerSocket ss, StatusListener listener) {
        while (!closed && !ss.isClosed()) {
            try {
                Socket s = ss.accept();
                s.setTcpNoDelay(true);
                synchronized (this) {
                    if (activeLink != null) activeLink.shutdown();
                    activeLink = new Link(s);
                }
                main.post(() -> listener.onStatus("PC connected. Continue sign-in on PC."));
            } catch (IOException e) {
                if (!closed) main.post(() -> listener.onStatus("TCP accept stopped"));
                break;
            }
        }
    }

    @Override public void close() {
        closed = true;
        synchronized (this) {
            if (activeLink != null) { activeLink.shutdown(); activeLink = null; }
        }
        if (server != null) {
            try { server.close(); } catch (IOException ignored) {}
            server = null;
        }
        if (acceptThread != null) {
            acceptThread.interrupt();
            acceptThread = null;
        }
        if (group != null) {
            group.close();
            group = null;
        }
    }

    private final class Link {
        private final Socket socket;
        private final TcpTransfer transfer;
        private final ArrayBlockingQueue<byte[]> queue = new ArrayBlockingQueue<>(32);
        private final LauncherSession session;
        private final Thread reader, writer;
        private volatile boolean dead;

        Link(Socket socket) throws IOException {
            this.socket = socket;
            this.transfer = new TcpTransfer(socket.getInputStream(), socket.getOutputStream());
            this.session = new LauncherSession(record -> {
                if (dead || !queue.offer(record)) throw new IllegalStateException("TCP writer unavailable");
            }, account);
            this.writer = new Thread(() -> {
                try { while (!dead) transfer.write(queue.take()); }
                catch (IOException | InterruptedException | RuntimeException e) { shutdown(); }
            }, "MobileGPU sign-in write");
            this.reader = new Thread(() -> {
                try {
                    byte[] record;
                    while (!dead && (record = transfer.read()) != null) session.receive(record, record.length);
                } catch (IOException | RuntimeException e) { /* session over */ }
                finally { shutdown(); }
            }, "MobileGPU sign-in read");
            writer.start();
            reader.start();
        }

        synchronized void shutdown() {
            if (dead) return;
            dead = true;
            session.close();
            queue.clear();
            try { socket.close(); } catch (IOException ignored) {}
            writer.interrupt();
            reader.interrupt();
        }
    }
}
