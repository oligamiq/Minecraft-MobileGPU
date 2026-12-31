package org.minecraftmobilegpu.video;
import java.nio.ByteBuffer;
import org.minecraftmobilegpu.protocol.Wire;

/** Version 1 encoded video payloads; sink owns session sequence and wire transfer. */
public final class VideoPacketizer {
    private VideoPacketizer() {}
    public interface Sink { boolean send(int type, byte[] payload); }
    public static byte[] config(int codec,int width,int height,int fps,byte[] csd) {
        if(csd==null||csd.length>Wire.MAX_PAYLOAD-8||width<1||width>4096||height<1||height>4096||fps<1||fps>240)
            throw new IllegalArgumentException("invalid video config");
        byte[] p=ByteBuffer.allocate(8+csd.length).put((byte)codec).put((byte)0)
            .putShort((short)width).putShort((short)height).putShort((short)fps).put(csd).array();
        Wire.validate(Wire.VIDEO_CONFIG,p);return p;
    }
    /** Partial rejection makes this session unusable for further frames until explicit reset/reconnect. */
    public static void frame(FrameQueue.Frame frame,Sink sink){
        byte[] data=frame.bytes();
        final int limit=Wire.MAX_PAYLOAD-24;
        for(int offset=0;offset<data.length;){
            int n=Math.min(limit,data.length-offset);
            int flags=(frame.key?1:0)|((offset+n==data.length)?2:0);
            byte[] p=ByteBuffer.allocate(24+n).putInt(frame.id).putInt(data.length).putInt(offset)
                .putLong(frame.ptsUs).putInt(flags).put(data,offset,n).array();
            Wire.validate(Wire.VIDEO_CHUNK,p);
            if(!sink.send(Wire.VIDEO_CHUNK,p))throw new IllegalStateException("video record rejected; close session or reset decoder config");
            offset+=n;
        }
    }
}
