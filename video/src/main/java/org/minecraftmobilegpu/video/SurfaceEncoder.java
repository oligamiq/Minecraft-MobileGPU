package org.minecraftmobilegpu.video;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaFormat;
import android.os.Build;
import android.os.Bundle;
import android.view.Surface;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;

/** Direct app-owned rendering surface; never uses MediaProjection or physical screen capture. */
public final class SurfaceEncoder implements AutoCloseable {
    public static final String AVC = "video/avc", HEVC = "video/hevc";
    public static final class Config {
        public final String mime;
        public final int width,height,fps;
        private final byte[] csd;
        Config(String m,int w,int h,int f,byte[] data) { mime=m;width=w;height=h;fps=f;csd=data.clone(); }
        public byte[] codecSpecificData(){ return csd.clone(); }
    }
    public static final class Output {
        public final Config config;
        public final FrameQueue.Frame frame;
        private Output(Config c,FrameQueue.Frame f) { config=c;frame=f; }
    }
    private final MediaCodec codec;
    private final Surface surface;
    private final String mime;
    private final int width,height,fps;
    private final FrameQueue queue;
    private final Object outputLock=new Object();
    private final AtomicBoolean stopping=new AtomicBoolean(false);
    private final AtomicBoolean requestSync=new AtomicBoolean(false);
    private Config pendingConfig,currentConfig;
    private final Thread reader;
    private volatile Exception failure;
    private volatile boolean producedFrame;
    private int frameId;
    private boolean closed;

    public SurfaceEncoder(String mime,int width,int height,int fps,int bitrate) throws IOException {
        if ((!AVC.equals(mime)&&!HEVC.equals(mime)) || width<16||width>4096||height<16||height>4096
                ||fps<1||fps>240||bitrate<100000||bitrate>100000000) throw new IllegalArgumentException("invalid encoder format");
        this.mime=mime;this.width=width;this.height=height;this.fps=fps;
        queue=new FrameQueue(3,8L*1024*1024);
        String name=findHardwareEncoder(mime,width,height,fps);
        if(name==null) throw new IOException("no suitable hardware surface encoder");
        MediaCodec c=MediaCodec.createByCodecName(name); Surface s=null;
        try {
            MediaFormat format=MediaFormat.createVideoFormat(mime,width,height);
            format.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
            format.setInteger(MediaFormat.KEY_BIT_RATE,bitrate);
            format.setInteger(MediaFormat.KEY_FRAME_RATE,fps);
            format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,1);
            if(Build.VERSION.SDK_INT>=29)format.setInteger(MediaFormat.KEY_MAX_B_FRAMES,0);
            c.configure(format,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);
            s=c.createInputSurface();
            c.start();
        }catch(RuntimeException ex){
            if(s!=null)s.release();
            c.release();
            throw new IOException("hardware encoder could not start",ex);
        }
        codec=c;surface=s;
        reader=new Thread(this::drain,"mobilegpu-codec-drain");
        reader.start();
    }
    public String codecName(){return codec.getName();}
    public Surface inputSurface(){return surface;}
    /** True only after the codec drains a real non-config frame from the renderer. */
    public boolean hasProducedFrame(){return producedFrame;}
    /** Replay codec configuration and require a new random-access frame for a new viewing epoch. */
    public void beginOutputSession(){
        synchronized(outputLock){queue.reset();pendingConfig=currentConfig;requestSync.set(true);}
    }
    /** Consumer must serialize outputs in poll order; new config always precedes its video frames. */
    public Output pollOutput() throws IOException {
        if(failure!=null)throw new IOException("encoder failed",failure);
        synchronized(outputLock){
            if(pendingConfig!=null){Config c=pendingConfig;pendingConfig=null;return new Output(c,null);}
            FrameQueue.Frame f=queue.poll();return f==null?null:new Output(null,f);
        }
    }
    private static String findHardwareEncoder(String mime,int w,int h,int fps){
        for(MediaCodecInfo info:new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos()){
            if(!info.isEncoder())continue;
            String n=info.getName().toLowerCase(Locale.ROOT);
            if(Build.VERSION.SDK_INT>=29){
                if(!info.isHardwareAccelerated()||info.isSoftwareOnly())continue;
            }else if(n.startsWith("omx.google.")||n.startsWith("c2.android.")||n.startsWith("c2.google."))continue;
            try{
                MediaCodecInfo.CodecCapabilities caps=info.getCapabilitiesForType(mime);
                boolean surface=false;for(int f:caps.colorFormats)surface|=f==MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface;
                if(surface&&caps.getVideoCapabilities().areSizeAndRateSupported(w,h,fps))return info.getName();
            }catch(IllegalArgumentException ex){/* unsupported MIME */}
        }
        return null;
    }
    private void publishConfig(byte[] csd){
        if(csd.length>16360)throw new IllegalStateException("codec config exceeds wire bound");
        synchronized(outputLock){queue.reset(); currentConfig=new Config(mime,width,height,fps,csd);pendingConfig=currentConfig;}
    }
    private static byte[] formatCsd(MediaFormat f){
        ByteArrayOutputStream b=new ByteArrayOutputStream();
        for(int i=0;i<3;i++){
            ByteBuffer v=f.getByteBuffer("csd-"+i);
            if(v!=null){ByteBuffer d=v.duplicate();if(d.remaining()>16360-b.size())throw new IllegalStateException("oversize CSD");
                byte[] a=new byte[d.remaining()];d.get(a);b.write(a,0,a.length);}
        }
        return b.toByteArray();
    }
    private void drain(){
        MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();
        try{
            while(!stopping.get()){
                if(requestSync.getAndSet(false)){
                    Bundle params=new Bundle();params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);codec.setParameters(params);
                }
                int index=codec.dequeueOutputBuffer(info,10000);
                if(index==MediaCodec.INFO_OUTPUT_FORMAT_CHANGED){publishConfig(formatCsd(codec.getOutputFormat()));continue;}
                if(index<0)continue;
                try{
                    if(info.size<=0)continue;
                    if(info.size>8*1024*1024)throw new IOException("encoded frame exceeds v1 maximum");
                    ByteBuffer source=codec.getOutputBuffer(index);if(source==null)throw new IOException("missing codec output");
                    ByteBuffer view=source.duplicate();
                    if(info.offset<0||info.offset>view.capacity()||info.size>view.capacity()-info.offset)throw new IOException("invalid codec offset");
                    view.clear();view.position(info.offset);view.limit(info.offset+info.size);
                    byte[] bytes=new byte[info.size];view.get(bytes);
                    if((info.flags&MediaCodec.BUFFER_FLAG_CODEC_CONFIG)!=0){
                        // Some encoders supply an explicit config buffer rather than format CSD.
                        if(currentConfig==null||currentConfig.codecSpecificData().length==0)publishConfig(bytes);
                    }else{
                        if(currentConfig==null)throw new IOException("video before codec config");
                        boolean key=(info.flags&MediaCodec.BUFFER_FLAG_KEY_FRAME)!=0;
                        FrameQueue.Offer result;
                        synchronized(outputLock){result=queue.offer(new FrameQueue.Frame(frameId++,info.presentationTimeUs,key,bytes));producedFrame=true;}
                        if(result==FrameQueue.Offer.REQUEST_KEY){
                            Bundle params=new Bundle();params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);codec.setParameters(params);
                        }
                    }
                }finally{codec.releaseOutputBuffer(index,false);}
            }
        }catch(Exception ex){if(!stopping.get())failure=ex;}
    }
    /** Owner must detach the game renderer from this Surface before close. */
    @Override public synchronized void close() throws IOException {
        if(closed)return;
        stopping.set(true);
        try{reader.join(2000);}catch(InterruptedException ex){Thread.currentThread().interrupt();throw new IOException("interrupted closing encoder",ex);}
        if(reader.isAlive())throw new IOException("encoder drain has not stopped; retain resources");
        try{codec.stop();} finally{try{codec.release();}finally{surface.release();closed=true;}}
        synchronized(outputLock){queue.reset();pendingConfig=null;currentConfig=null;}
    }
}
