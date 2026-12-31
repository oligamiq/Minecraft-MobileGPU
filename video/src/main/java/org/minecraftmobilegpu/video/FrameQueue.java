package org.minecraftmobilegpu.video;

import java.util.ArrayDeque;
import java.util.Objects;

/** A bounded queue that never resumes a discarded inter-frame prediction chain without a keyframe. */
public final class FrameQueue {
    public enum Offer { ACCEPTED, REQUEST_KEY, DROPPED_WAIT_KEY }
    public static final class Frame {
        public final int id;
        public final long ptsUs;
        public final boolean key;
        private final byte[] data;
        public Frame(int id, long ptsUs, boolean key, byte[] data) {
            if (ptsUs < 0 || data == null || data.length == 0 || data.length > 8*1024*1024)
                throw new IllegalArgumentException("invalid encoded frame");
            this.id=id; this.ptsUs=ptsUs; this.key=key; this.data=data.clone();
        }
        public int size() { return data.length; }
        public byte[] bytes() { return data.clone(); }
    }
    private final int maxFrames;
    private final long maxBytes;
    private final ArrayDeque<Frame> queue = new ArrayDeque<>();
    private long pending;
    private boolean waitingForKey = true;

    public FrameQueue(int maxFrames, long maxBytes) {
        if (maxFrames < 1 || maxBytes < 1) throw new IllegalArgumentException("invalid queue limits");
        this.maxFrames=maxFrames; this.maxBytes=maxBytes;
    }
    public synchronized Offer offer(Frame f) {
        Objects.requireNonNull(f);
        if (f.size() > maxBytes) {
            reset();
            return Offer.REQUEST_KEY;
        }
        if (waitingForKey && !f.key) return Offer.DROPPED_WAIT_KEY;
        if (queue.size() >= maxFrames || pending > maxBytes - f.size()) {
            reset();
            if (!f.key) return Offer.REQUEST_KEY;
        }
        if (f.key) waitingForKey=false;
        queue.addLast(f);
        pending+=f.size();
        notifyAll();
        return Offer.ACCEPTED;
    }
    public synchronized Frame poll() {
        Frame f=queue.pollFirst();
        if (f!=null) pending-=f.size();
        return f;
    }
    public synchronized long pendingBytes() { return pending; }
    public synchronized void reset() {
        queue.clear(); pending=0; waitingForKey=true;
    }
}
