package org.minecraftmobilegpu.android.auth;

import org.minecraftmobilegpu.protocol.Wire;

/**
 * Launcher-only wire session: receives one Microsoft authorization code from the
 * PC browser sign-in. Tokens never leave the phone. No input or video.
 */
public final class LauncherSession implements AutoCloseable {
    /** Must enqueue without blocking and throw if the record cannot be queued. */
    public interface Sender { void send(byte[] record); }
    public interface Done { void done(boolean success); }
    /** Redeems the code, checks ownership and saves the account. Must not log the code. */
    public interface Account { void signIn(String code, Done done); }
    private final Sender sender;
    private final Account account;
    private final Wire.Sequence incoming = new Wire.Sequence();
    private final Wire.Sequence outgoing = new Wire.Sequence();
    private boolean active, requested, submitted, finished, closed;

    public LauncherSession(Sender sender, Account account) {
        this.sender = sender; this.account = account;
    }
    public synchronized boolean active() { return active && !closed; }

    public void receive(byte[] data, int length) {
        String code = null;
        try {
            synchronized (this) {
                if (closed) throw new IllegalStateException("closed");
                Wire.Record r = Wire.decode(data, length);
                incoming.accept(r.seq);
                if (!active) {
                    if (r.type != Wire.HELLO) throw new IllegalArgumentException("HELLO first");
                    send(Wire.HELLO_ACK, r.payload);
                    active = true;
                    return;
                }
                switch (r.type) {
                    case Wire.AUTH_REQUEST:
                        if (requested) throw new IllegalArgumentException("duplicate request");
                        requested = true;
                        send(Wire.AUTH_STATE, new byte[]{1});
                        break;
                    case Wire.AUTH_CODE:
                        if (!requested || submitted || finished) throw new IllegalArgumentException("unexpected code");
                        submitted = true;
                        send(Wire.AUTH_STATE, new byte[]{2});
                        code = new String(r.payload, java.nio.charset.StandardCharsets.US_ASCII);
                        break;
                    case Wire.AUTH_CANCEL: finish(3); break;
                    case Wire.PING: send(Wire.PONG, r.payload); break;
                    default: throw new IllegalArgumentException("wrong launcher record");
                }
            }
            // Outside the monitor: the account chain may call back synchronously.
            if (code != null) account.signIn(code, success -> {
                synchronized (LauncherSession.this) {
                    if (closed) return;
                    try { finish(success ? 0 : 4); } catch (RuntimeException e) { close(); }
                }
            });
        } catch (RuntimeException e) { close(); throw e; }
    }
    private void finish(int result) {
        if (finished) return;
        finished = true;
        send(Wire.AUTH_RESULT, new byte[]{(byte) result});
    }
    private void send(int type, byte[] payload) {
        sender.send(Wire.encode(type, outgoing.next(), payload));
    }
    @Override public synchronized void close() { closed = true; }
}
