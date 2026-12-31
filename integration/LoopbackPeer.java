import org.minecraftmobilegpu.android.RemoteSession;
import org.minecraftmobilegpu.android.auth.LauncherAuthController;
import org.minecraftmobilegpu.android.auth.LauncherSession;
import mobilegpu.auth.DeviceFlow;
import java.util.concurrent.*;
import org.minecraftmobilegpu.protocol.Wire;
import java.io.*;
import org.minecraftmobilegpu.video.FrameQueue;
import org.minecraftmobilegpu.video.VideoPacketizer;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.*;

/** Test-only, local named-pipe fixture. No Android framework, network or USB. */
public final class LoopbackPeer {
    static final class ObservedSink implements RemoteSession.Sink {
        boolean grab=false;
        final List<String> events=new ArrayList<>();
        public boolean grabbing(){return grab;}
        public void key(int key,int scan,int action,int modifiers){events.add("KEY "+key+" "+scan+" "+action+" "+modifiers);}
        public void button(int button,int action,int modifiers){events.add("BUTTON "+button+" "+action+" "+modifiers);}
        public void relative(float x,float y){events.add("REL "+x+" "+y);}
        public void absolute(float x,float y){events.add("ABS "+x+" "+y);}
        public void scroll(float x,float y){events.add("SCROLL "+x+" "+y);}
        public void text(String text){events.add("TEXT "+text); if(text.equals("capture-test"))grab=true;}
    }
    static void check(boolean ok,String why){if(!ok)throw new AssertionError(why);}
    static final class PipeRecords {
        final DataInputStream in; final DataOutputStream out; final Wire.Sequence outgoing=new Wire.Sequence();
        PipeRecords(InputStream in,OutputStream out){this.in=new DataInputStream(in);this.out=new DataOutputStream(out);}
        byte[] read()throws IOException{
            // Two-byte length is ONLY a fixture envelope that preserves one
            // simulated AOA transfer; it is not MCPG framing or product TCP.
            int hi=in.read(); if(hi<0)return null;
            int lo=in.read(); if(lo<0)throw new EOFException("truncated fixture envelope");
            int size=(hi<<8)|lo;
            if(size<Wire.HEADER_SIZE||size>Wire.MAX_RECORD)throw new IOException("fixture envelope size");
            byte[] data=new byte[size];in.readFully(data);return data;
        }
        void send(int type,byte[] payload){
            byte[] bytes=Wire.encode(type,outgoing.next(),payload);
            try{out.writeShort(bytes.length);out.write(bytes);out.flush();}
            catch(IOException e){throw new UncheckedIOException(e);}
        }
        void video(byte[] frame){
            send(Wire.VIDEO_CONFIG,VideoPacketizer.config(1,640,480,30,new byte[0]));
            FrameQueue queue=new FrameQueue(2,Wire.MAX_FRAME);
            check(queue.offer(new FrameQueue.Frame(42,1234567L,true,frame))==FrameQueue.Offer.ACCEPTED,"queue");
            final int[] chunks={0};
            VideoPacketizer.frame(queue.poll(),(type,payload)->{
                if(chunks[0]==0)check(payload.length==Wire.MAX_PAYLOAD,"first full-size chunk");
                send(type,payload);chunks[0]++;return true;
            });
            check(chunks[0]>=2,"packetizer must split actual encoded frame");
            System.out.println("Java VideoPacketizer: "+frame.length+" encoded bytes, "+chunks[0]+" chunks");
        }
    }
    /** Fake provider and account chain: no network, account or credentials. */
    static void login(String mode,InputStream input,OutputStream output)throws Exception{
        PipeRecords records=new PipeRecords(input,output);
        ScheduledExecutorService worker=Executors.newSingleThreadScheduledExecutor();
        final int[] saved={0},opened={0};
        LauncherSession session=new LauncherSession(1,bytes->{
            try{records.out.writeShort(bytes.length);records.out.write(bytes);records.out.flush();}
            catch(IOException e){throw new UncheckedIOException(e);}
        });
        LauncherAuthController controller=new LauncherAuthController(!"login-gated".equals(mode),
            (task,delay)->worker.schedule(task,delay,TimeUnit.MILLISECONDS),
            ()->{
                opened[0]++;
                DeviceFlow flow=new DeviceFlow(()->System.nanoTime()/1000000L,(uri,form)->{
                    Map<String,Object> m=new HashMap<>();
                    if(uri.getPath().endsWith("devicecode")){
                        m.put("device_code","fake-device-code");m.put("user_code","FAKE-123");
                        m.put("verification_uri","https://www.microsoft.com/link");
                        m.put("expires_in",60);m.put("interval",1);
                    }else{m.put("access_token","fake-access");m.put("refresh_token","fake-refresh");}
                    return m;
                },"00000000-0000-0000-0000-000000000000","fake.scope",true);
                return LauncherAuthController.deviceFlowAttempt(flow,()->{});
            },
            (tokens,current)->new LauncherAuthController.Candidate(){
                public boolean commitVerifiedAccount(){saved[0]++;return true;}
                public void close(){}
            },session);
        session.bind(controller);
        try{
            byte[] record;
            while((record=records.read())!=null){
                boolean first=!session.active();
                session.receive(record,record.length);
                if(first&&"login-success".equals(mode))check(controller.armLocally(1),"local consent");
            }
        }finally{session.close();controller.close();worker.shutdownNow();}
        int expected="login-success".equals(mode)?1:0;
        check(opened[0]==expected&&saved[0]==expected,"provider/save count "+opened[0]+"/"+saved[0]);
        System.out.println("PASS Java LauncherSession "+mode);
    }
    public static void main(String[] args)throws Exception{
        if(args.length!=4)throw new IllegalArgumentException("mode host-to-phone phone-to-host h264");
        String mode=args[0];
        if(mode.startsWith("login-")){
            try(InputStream in=new FileInputStream(args[1]);OutputStream out=new FileOutputStream(args[2])){login(mode,in,out);}
            return;
        }
        byte[] fixture=Files.readAllBytes(Paths.get(args[3]));
        check(fixture.length>Wire.MAX_PAYLOAD-24&&fixture.length<Wire.MAX_FRAME,"fixture size");
        ObservedSink sink=new ObservedSink();
        boolean malformed=false,first=true;
        try(InputStream input=new FileInputStream(args[1]);OutputStream output=new FileOutputStream(args[2])){
            PipeRecords records=new PipeRecords(input,output);
            RemoteSession session=new RemoteSession(sink,records::send);
            try{
                for(;;){
                    byte[] record=records.read(); if(record==null)break;
                    try{session.receive(record,record.length);}
                    catch(IllegalArgumentException e){
                        if(!"malformed".equals(mode))throw e;
                        malformed=true;
                        check(!session.active(),"malformed must close RemoteSession");
                        System.out.println("Android rejected malformed record: "+e.getMessage());
                        break;
                    }
                    if(first){
                        first=false;
                        check(session.active(),"HELLO activates session");
                        if("good".equals(mode))records.video(fixture);
                    }
                    session.captureChanged();
                }
            }finally{session.close();}
            check(!session.active(),"session closed");
        }
        List<String> expected;
        if("good".equals(mode)){
            expected=Arrays.asList("KEY 292 60 1 1","ABS 0.0 1.0","BUTTON 1 1 1",
                "KEY 292 60 0 0","BUTTON 1 0 0","TEXT capture-test","REL -1.5 2.0","SCROLL -0.5 1.0");
        }else{
            check(malformed=="malformed".equals(mode),"expected only targeted malformed scenario");
            expected=Arrays.asList("KEY 65 4 1 0","BUTTON 0 1 0","KEY 65 4 0 0","BUTTON 0 0 0");
        }
        check(sink.events.equals(expected),"Android sink exact order mismatch: "+sink.events);
        for(String event:sink.events)System.out.println("Android sink: "+event);
        System.out.println("PASS Java RemoteSession "+mode+" (exact input order, held-state release, closed)");
    }
}
