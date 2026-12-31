package org.minecraftmobilegpu.video;

import java.io.IOException;
import java.util.Objects;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.LongConsumer;
import java.util.function.LongSupplier;
import org.minecraftmobilegpu.protocol.Wire;

/** Encoder-to-USB worker. Session epochs prohibit stale output after fast reconnect. */
public final class VideoPump implements AutoCloseable {
    public interface Source {
        void begin() throws IOException;
        Unit poll() throws IOException;
    }
    public interface GenerationSink {
        boolean send(long generation,int type,byte[] payload);
    }
    public static final class Unit {
        private final byte[] config;
        private final FrameQueue.Frame frame;
        private Unit(byte[] c,FrameQueue.Frame f){config=c;frame=f;}
        public static Unit config(int codec,int w,int h,int fps,byte[] csd){
            return new Unit(VideoPacketizer.config(codec,w,h,fps,csd),null);
        }
        public static Unit frame(FrameQueue.Frame f){return new Unit(null,Objects.requireNonNull(f));}
    }
    private final Source source;
    private final LongSupplier session;
    private final GenerationSink sink;
    private final LongConsumer onFailure;
    private final AtomicBoolean running=new AtomicBoolean();
    private Thread worker;
    private long observed=0,blocked=0;
    private boolean configured;
    private volatile boolean closed;

    public VideoPump(Source source,LongSupplier session,GenerationSink sink,LongConsumer onFailure){
        this.source=Objects.requireNonNull(source);this.session=Objects.requireNonNull(session);
        this.sink=Objects.requireNonNull(sink);this.onFailure=Objects.requireNonNull(onFailure);
    }
    public VideoPump(SurfaceEncoder encoder,LongSupplier session,GenerationSink sink,LongConsumer onFailure){
        this(new Source(){
            @Override public void begin(){encoder.beginOutputSession();}
            @Override public Unit poll()throws IOException{
                SurfaceEncoder.Output o=encoder.pollOutput();
                if(o==null)return null;
                if(o.config!=null){
                    SurfaceEncoder.Config c=o.config;
                    return Unit.config(SurfaceEncoder.AVC.equals(c.mime)?1:2,c.width,c.height,c.fps,c.codecSpecificData());
                }
                return Unit.frame(o.frame);
            }
        },session,sink,onFailure);
    }
    /** Single worker; deterministic step is also used by host-side tests. */
    void step()throws IOException{
        long gen=session.getAsLong();
        if(gen==0){observed=0;configured=false;return;}
        if(gen==blocked)return;
        if(gen!=observed){source.begin();observed=gen;configured=false;}
        Unit u=source.poll();if(u==null)return;
        try{
            if(u.config!=null){
                if(!sink.send(gen,Wire.VIDEO_CONFIG,u.config))throw new IllegalStateException("video config rejected");
                configured=true;
            }else{
                if(!configured)throw new IllegalStateException("frame before configuration");
                VideoPacketizer.frame(u.frame,(t,p)->sink.send(gen,t,p));
            }
        }catch(RuntimeException e){blocked=gen;configured=false;onFailure.accept(gen);}
    }
    public synchronized void start(){
        if(closed||worker!=null)throw new IllegalStateException("pump already started or closed");
        running.set(true);
        worker=new Thread(()->{
            try{
                while(running.get()){
                    step();
                    Thread.sleep(2);
                }
            }catch(InterruptedException e){Thread.currentThread().interrupt();}
            catch(IOException|RuntimeException e){long gen=session.getAsLong();if(gen!=0)onFailure.accept(gen);}
            finally{running.set(false);}
        },"mobilegpu-video-pump");worker.start();
    }
    /** Stop pump before tearing down transport; never closes the game-owned encoder Surface. */
    @Override public synchronized void close()throws IOException{
        closed=true;running.set(false);
        if(worker==null)return;
        worker.interrupt();
        if(Thread.currentThread()==worker)return;
        try{worker.join(2000);}catch(InterruptedException e){Thread.currentThread().interrupt();throw new IOException("interrupted stopping video pump",e);}
        if(worker.isAlive())throw new IOException("video pump did not stop");
    }
}
