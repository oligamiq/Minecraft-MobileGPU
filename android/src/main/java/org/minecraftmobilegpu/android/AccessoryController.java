package org.minecraftmobilegpu.android;

import android.app.Activity;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.widget.Toast;
import org.minecraftmobilegpu.protocol.Wire;
import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Explicitly started Wi-Fi Direct remote session (Activity or game-service owned).
 * Except sendVideo(), public methods and all game input dispatch run on main.
 */
public final class AccessoryController implements AutoCloseable {
    public interface Readiness { boolean ready(); }
    public interface Status { void activeChanged(boolean active); }
    public static final int DEFAULT_PORT = 40613;

    private final Context context;
    private final Activity foregroundActivity;
    private final Status status;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final RemoteSession.Sink sink;
    private final Readiness readiness;
    private volatile WifiDirectGroup group;
    private volatile ServerSocket server;
    private volatile Thread acceptThread;
    private volatile Link link;
    private long nextGeneration;
    private boolean disposed;
    private volatile String lastInfo = "";

    public AccessoryController(Activity activity, RemoteSession.Sink sink, Readiness readiness) {
        this(activity, activity, sink, readiness, active -> {});
    }

    public AccessoryController(Context context, RemoteSession.Sink sink, Readiness readiness, Status status) {
        this(context, null, sink, readiness, status);
    }

    private AccessoryController(Context context, Activity foregroundActivity, RemoteSession.Sink sink,
                                Readiness readiness, Status status) {
        assertMain();
        this.context = context.getApplicationContext();
        this.foregroundActivity = foregroundActivity;
        this.sink = sink;
        this.readiness = readiness;
        this.status = status;
    }

    private static void assertMain() {
        if (Looper.myLooper() != Looper.getMainLooper()) throw new IllegalStateException("main thread required");
    }

    private void toast(String s) {
        main.post(() -> Toast.makeText(context, s, Toast.LENGTH_LONG).show());
    }

    public String connectionInfo() { return lastInfo; }

    public void toggle() {
        if (foregroundActivity == null) throw new IllegalStateException("local Activity required");
        toggle(foregroundActivity);
    }

    public void toggle(Activity activity) {
        assertMain();
        if (disposed) return;
        if (server != null || link != null || group != null) {
            stop();
            toast("Remote PC stopped");
            return;
        }
        if (foregroundActivity != null && !activity.hasWindowFocus()) {
            toast("Game input is not ready");
            return;
        }
        if (!readiness.ready()) {
            toast("Game input is not ready");
            return;
        }
        WifiDirectGroup g = new WifiDirectGroup(context);
        group = g;
        g.start(activity, new WifiDirectGroup.Listener() {
            @Override public void onReady(String ssid, String passphrase, String hostIp) {
                if (disposed || group != g) return;
                try {
                    ServerSocket ss = new ServerSocket();
                    ss.setReuseAddress(true);
                    ss.bind(new InetSocketAddress(DEFAULT_PORT));
                    server = ss;
                    lastInfo = "SSID: " + ssid + "  Pass: " + passphrase + "  (" + hostIp + ":" + DEFAULT_PORT + ")";
                    toast("Wi-Fi Direct: " + lastInfo);
                    Thread t = new Thread(() -> acceptLoop(ss), "MobileGPU remote accept");
                    acceptThread = t;
                    t.start();
                } catch (IOException e) {
                    stop();
                    toast("Cannot open TCP port " + DEFAULT_PORT);
                }
            }
            @Override public void onError(String message) {
                if (group == g) stop();
                toast(message);
            }
        });
    }

    private void acceptLoop(ServerSocket ss) {
        while (!disposed && !ss.isClosed()) {
            try {
                Socket s = ss.accept();
                s.setTcpNoDelay(true);
                main.post(() -> {
                    if (disposed || server != ss) {
                        try { s.close(); } catch (IOException ignored) {}
                        return;
                    }
                    Link old = link;
                    if (old != null) { old.shutdown(); old.release(); old.notifyInactive(); }
                    try {
                        Link l = new Link(s);
                        link = l;
                        l.start();
                        toast("Remote PC connected");
                    } catch (IOException e) {
                        try { s.close(); } catch (IOException ignored) {}
                    }
                });
            } catch (IOException e) {
                break;
            }
        }
    }

    public void stop() {
        assertMain();
        lastInfo = "";
        ServerSocket ss = server;
        server = null;
        if (ss != null) { try { ss.close(); } catch (IOException ignored) {} }
        Thread t = acceptThread;
        acceptThread = null;
        if (t != null) t.interrupt();
        WifiDirectGroup g = group;
        group = null;
        if (g != null) g.close();
        Link l = link;
        if (l != null) {
            link = null;
            l.shutdown();
            l.release();
            l.notifyInactive();
        }
    }

    public void captureChanged() {
        assertMain();
        Link l = link;
        if (l != null && !l.dead.get()) {
            try { l.session.captureChanged(); } catch (RuntimeException e) { l.fail(); }
        }
    }

    public boolean active() { return sessionGeneration() != 0; }

    public long sessionGeneration() {
        Link l = link;
        return l != null && !l.dead.get() && l.active ? l.generation : 0;
    }

    public boolean sendVideo(int type, byte[] payload) {
        return sendVideo(sessionGeneration(), type, payload);
    }

    public boolean sendVideo(long generation, int type, byte[] payload) {
        if (type != Wire.VIDEO_CONFIG && type != Wire.VIDEO_CHUNK)
            throw new IllegalArgumentException("not video");
        Link l = link;
        if (generation == 0 || l == null || l.generation != generation || !l.active || l.dead.get())
            return false;
        try { l.enqueue(type, payload); return true; }
        catch (RuntimeException e) { l.fail(); return false; }
    }

    @Override public void close() {
        assertMain();
        if (disposed) return;
        disposed = true;
        stop();
    }

    private final class Link {
        final long generation = ++nextGeneration;
        final Socket socket;
        final TcpTransfer transfer;
        final Wire.Sequence outgoing = new Wire.Sequence();
        final ArrayBlockingQueue<byte[]> queue = new ArrayBlockingQueue<>(128);
        final RemoteSession session;
        final AtomicBoolean dead = new AtomicBoolean();
        final AtomicBoolean notifiedActive = new AtomicBoolean();
        final Thread reader, writer;
        volatile boolean active;
        long queuedBytes;

        Link(Socket socket) throws IOException {
            this.socket = socket;
            this.transfer = new TcpTransfer(socket.getInputStream(), socket.getOutputStream());
            RemoteSession.Sink mainSink = new RemoteSession.Sink() {
                @Override public boolean grabbing() {
                    if (Looper.myLooper() == Looper.getMainLooper()) return sink.grabbing();
                    final boolean[] res = new boolean[1];
                    runSync(() -> res[0] = sink.grabbing());
                    return res[0];
                }
                @Override public void key(int key, int scan, int action, int mod) { runSync(() -> sink.key(key, scan, action, mod)); }
                @Override public void button(int b, int a, int m) { runSync(() -> sink.button(b, a, m)); }
                @Override public void relative(float x, float y) { runSync(() -> sink.relative(x, y)); }
                @Override public void absolute(float x, float y) { runSync(() -> sink.absolute(x, y)); }
                @Override public void scroll(float h, float v) { runSync(() -> sink.scroll(h, v)); }
                @Override public void text(String t) { runSync(() -> sink.text(t)); }
            };
            this.session = new RemoteSession(mainSink, this::enqueue);
            this.writer = new Thread(() -> {
                try { while (!dead.get()) transfer.write(take()); }
                catch (IOException | InterruptedException | RuntimeException e) { fail(); }
            }, "MobileGPU-tcp-write");
            this.reader = new Thread(() -> {
                try {
                    byte[] record;
                    while (!dead.get() && (record = transfer.read()) != null) {
                        session.receive(record, record.length);
                        if (session.active() && !active) {
                            active = true;
                            if (notifiedActive.compareAndSet(false, true)) {
                                main.post(() -> status.activeChanged(true));
                            }
                        }
                    }
                } catch (IOException | RuntimeException ignored) {}
                finally { fail(); }
            }, "MobileGPU-tcp-read");
        }

        void start() { writer.start(); reader.start(); }

        synchronized void enqueue(int type, byte[] payload) {
            if (dead.get()) throw new IllegalStateException("closed");
            byte[] encoded = Wire.encode(type, outgoing.next(), payload);
            if (queuedBytes + payload.length > 2 * 1024 * 1024 || !queue.offer(encoded)) {
                throw new IllegalStateException("outbound queue full");
            }
            queuedBytes += payload.length;
        }

        synchronized byte[] take() throws InterruptedException {
            while (queue.isEmpty() && !dead.get()) wait(50);
            if (dead.get()) throw new InterruptedException("closed");
            byte[] record = queue.poll();
            if (record != null) queuedBytes -= Math.max(0, record.length - 16);
            return record;
        }

        void runSync(Runnable r) {
            if (Looper.myLooper() == Looper.getMainLooper()) { r.run(); return; }
            CountDownLatch latch = new CountDownLatch(1);
            main.post(() -> {
                try { if (!dead.get()) r.run(); }
                finally { latch.countDown(); }
            });
            try { latch.await(); }
            catch (InterruptedException e) { Thread.currentThread().interrupt(); throw new IllegalStateException("interrupted"); }
        }

        void fail() {
            shutdown();
            Runnable cleanup = () -> {
                if (link == this) {
                    link = null;
                    release();
                    notifyInactive();
                    toast("Remote PC disconnected");
                }
            };
            if (Looper.myLooper() == Looper.getMainLooper()) cleanup.run();
            else main.post(cleanup);
        }

        void shutdown() {
            if (!dead.compareAndSet(false, true)) return;
            active = false;
            synchronized (this) { notifyAll(); queue.clear(); queuedBytes = 0; }
            try { socket.close(); } catch (IOException ignored) {}
            writer.interrupt();
            reader.interrupt();
        }

        void release() { session.close(); }

        void notifyInactive() {
            if (notifiedActive.compareAndSet(true, false)) status.activeChanged(false);
        }
    }
}
