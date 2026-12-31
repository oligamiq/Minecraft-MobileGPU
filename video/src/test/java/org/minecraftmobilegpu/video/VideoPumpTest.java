package org.minecraftmobilegpu.video;
import org.minecraftmobilegpu.protocol.Wire;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;

public final class VideoPumpTest{
    static void req(boolean x,String m){if(!x)throw new AssertionError(m);}
    public static void main(String[] args)throws Exception{
        final long[] generation={0}; final boolean[] reject={false};
        final int[] begins={0},failures={0};
        ArrayDeque<VideoPump.Unit> units=new ArrayDeque<>();
        List<Integer> sent=new ArrayList<>();
        VideoPump.Source source=new VideoPump.Source(){
            public void begin(){begins[0]++;}
            public VideoPump.Unit poll(){return units.pollFirst();}
        };
        VideoPump pump=new VideoPump(source,()->generation[0],(gen,type,payload)->{sent.add(type);Wire.validate(type,payload);return !reject[0];},gen->failures[0]++);
        units.add(VideoPump.Unit.config(1,640,480,60,new byte[]{0,0,0,1,103}));
        units.add(VideoPump.Unit.frame(new FrameQueue.Frame(1,10,true,new byte[20000])));
        pump.step();req(begins[0]==0&&sent.isEmpty(),"must not send before handshake");
        generation[0]=1;pump.step();pump.step();
        req(begins[0]==1&&sent.size()==3&&sent.get(0)==Wire.VIDEO_CONFIG,"config first then chunked frame");
        generation[0]=2;units.add(VideoPump.Unit.config(1,640,480,60,new byte[]{1}));pump.step();req(begins[0]==2,"fresh session config reset");
        reject[0]=true;units.add(VideoPump.Unit.frame(new FrameQueue.Frame(2,20,true,new byte[20000])));pump.step();
        req(failures[0]==1,"failed chunk ends session");
        int count=sent.size();pump.step();req(sent.size()==count,"no sends until new generation");
        generation[0]=3;reject[0]=false;
        units.add(VideoPump.Unit.config(1,640,480,60,new byte[]{1}));pump.step();req(begins[0]==3,"resume with new session");
        pump.close();
        java.util.concurrent.CountDownLatch stopped=new java.util.concurrent.CountDownLatch(1);
        final long[] fatalGeneration={-1};
        VideoPump fatal=new VideoPump(new VideoPump.Source(){
            public void begin()throws java.io.IOException{throw new java.io.IOException("encoder failure");}
            public VideoPump.Unit poll(){return null;}
        },()->7L,(gen,t,p)->true,gen->{fatalGeneration[0]=gen;stopped.countDown();});
        fatal.start();
        req(stopped.await(2,java.util.concurrent.TimeUnit.SECONDS),"fatal callback");
        fatal.close();
        req(fatalGeneration[0]==0,"encoder failure must distinguish permanent pump death from USB epoch");
        System.out.println("VIDEO_PUMP_PASS");
    }
}
