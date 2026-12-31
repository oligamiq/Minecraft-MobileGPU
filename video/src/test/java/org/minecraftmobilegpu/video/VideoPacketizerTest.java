package org.minecraftmobilegpu.video;
import java.util.Arrays;
import org.minecraftmobilegpu.protocol.Wire;

public final class VideoPacketizerTest {
    static void req(boolean x,String m){if(!x)throw new AssertionError(m);}
    public static void main(String[] args){
        byte[] data=new byte[50000];for(int i=0;i<data.length;i++)data[i]=(byte)i;
        FrameQueue.Frame framed=new FrameQueue.Frame(53,12345,true,data);
        Wire.VideoAssembler a=new Wire.VideoAssembler();
        final int[] count={0};
        final Wire.VideoFrame[] out={null};
        VideoPacketizer.frame(framed,(type,payload)->{
            byte[] bytes=Wire.encode(type,count[0]++,payload);
            req(bytes.length<=Wire.MAX_RECORD,"USB packet size");
            Wire.VideoFrame complete=a.accept(Wire.decode(bytes));if(complete!=null)out[0]=complete;
            return true;
        });
        req(count[0]==4&&out[0]!=null&&out[0].frameId==53&&out[0].ptsUs==12345&&out[0].key&&Arrays.equals(out[0].data,data),"frame exact");
        byte[] cfg=VideoPacketizer.config(1,1920,1080,60,new byte[]{0,0,0,1,103});
        Wire.validate(Wire.VIDEO_CONFIG,cfg);req(cfg.length==13,"config size");
        final int[] failCount={0};boolean failed=false;
        try{VideoPacketizer.frame(framed,(t,p)->++failCount[0]<2);}catch(IllegalStateException e){failed=true;}
        req(failed&&failCount[0]==2,"stop immediately after partial write rejection");
        System.out.println("VIDEO_PACKETIZER_PASS");
    }
}
