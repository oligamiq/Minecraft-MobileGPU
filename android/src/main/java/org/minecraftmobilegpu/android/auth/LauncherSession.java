package org.minecraftmobilegpu.android.auth;

import mobilegpu.auth.AuthChallengeCodec;
import mobilegpu.auth.DeviceFlow;
import org.minecraftmobilegpu.protocol.Wire;

/**
 * Launcher-only wire session: binds one accessory connection to
 * LauncherAuthController. No input, video or secrets. receive() and close() are
 * single-thread owned; controller callbacks may arrive on worker threads.
 */
public final class LauncherSession implements LauncherAuthController.PublicSink, AutoCloseable {
    /** Must enqueue without blocking and throw if the record cannot be queued. */
    public interface Sender { void send(byte[] record); }
    private final long generation;
    private final Sender sender;
    private final Wire.Sequence incoming = new Wire.Sequence();
    private final Wire.Sequence outgoing = new Wire.Sequence();
    private LauncherAuthController controller;
    private boolean active;
    private volatile boolean closed;

    public LauncherSession(long generation, Sender sender) {
        this.generation = generation; this.sender = sender;
    }
    /** Controller is built with this session as its sink, then bound once. */
    public void bind(LauncherAuthController value) {
        if (controller != null) throw new IllegalStateException("already bound");
        controller = value;
    }
    public boolean active() { return active && !closed; }

    public void receive(byte[] data, int length) {
        if (closed || controller == null) throw new IllegalStateException("not usable");
        try {
            Wire.Record r = Wire.decode(data, length);
            incoming.accept(r.seq);
            if (!active) {
                if (r.type != Wire.HELLO) throw new IllegalArgumentException("HELLO first");
                send(Wire.HELLO_ACK, r.payload);
                active = true;
                controller.sessionOpened(generation);
                return;
            }
            switch (r.type) {
                case Wire.AUTH_REQUEST:
                    if (!controller.pcStart(generation)) throw new IllegalArgumentException("request rejected");
                    break;
                case Wire.AUTH_CANCEL: controller.pcCancel(generation); break;
                case Wire.PING: send(Wire.PONG, r.payload); break;
                default: throw new IllegalArgumentException("wrong launcher record");
            }
        } catch (RuntimeException e) { close(); throw e; }
    }

    private synchronized void send(int type, byte[] payload) {
        sender.send(Wire.encode(type, outgoing.next(), payload));
    }
    private boolean offer(long g, int type, byte[] payload) {
        if (closed || g != generation) return false;
        try { send(type, payload); return true; }
        catch (RuntimeException e) { return false; }
    }
    @Override public boolean challenge(long g, DeviceFlow.PublicChallenge value) {
        return offer(g, Wire.AUTH_CHALLENGE, AuthChallengeCodec.encode(value));
    }
    @Override public boolean status(long g, LauncherAuthController.Status status) {
        return offer(g, status.terminal() ? Wire.AUTH_RESULT : Wire.AUTH_STATE,
                new byte[]{(byte) status.code()});
    }
    @Override public void close() {
        if (closed) return;
        closed = true;
        if (controller != null) controller.sessionClosed(generation);
    }
}
