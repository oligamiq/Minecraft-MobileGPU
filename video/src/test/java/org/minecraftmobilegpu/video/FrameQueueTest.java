package org.minecraftmobilegpu.video;
import java.util.Arrays;

public final class FrameQueueTest {
    private static void req(boolean b, String msg) { if (!b) throw new AssertionError(msg); }
    private static FrameQueue.Frame f(int id, boolean key, int bytes) { byte[] v=new byte[bytes]; Arrays.fill(v, (byte)id); return new FrameQueue.Frame(id, id*1000L, key, v); }
    public static void main(String[] args) {
        FrameQueue q = new FrameQueue(2, 12);
        req(q.offer(f(1,false,4))==FrameQueue.Offer.DROPPED_WAIT_KEY, "initial P-frame rejected");
        req(q.offer(f(2,true,4))==FrameQueue.Offer.ACCEPTED, "initial keyframe accepted");
        req(q.offer(f(3,false,4))==FrameQueue.Offer.ACCEPTED,"delta accepted");
        req(q.offer(f(4,false,4))==FrameQueue.Offer.REQUEST_KEY, "overflow clears chain and requests keyframe");
        req(q.poll()==null,"no stale packets after overflow");
        req(q.offer(f(5,false,4))==FrameQueue.Offer.DROPPED_WAIT_KEY,"drop until IDR");
        req(q.offer(f(6,true,4))==FrameQueue.Offer.ACCEPTED,"new IDR accepted");
        req(q.poll().id==6,"new key starts fresh chain");
        req(q.offer(f(7,false,4))==FrameQueue.Offer.ACCEPTED,"next delta accepted");
        req(q.poll().id==7,"FIFO");
        req(q.offer(f(8,true,13))==FrameQueue.Offer.REQUEST_KEY,"oversize never queued");
        req(q.pendingBytes()==0,"bounded");
        req(q.offer(f(9,true,4))==FrameQueue.Offer.ACCEPTED,"restart");
        q.reset();
        req(q.offer(f(10,false,4))==FrameQueue.Offer.DROPPED_WAIT_KEY,"format reset requires IDR");
        boolean bad=false;try{new FrameQueue(0, 12);}catch(IllegalArgumentException e){bad=true;}
        req(bad,"invalid capacity rejected");
        System.out.println("FRAME_QUEUE_PASS");
    }
}
