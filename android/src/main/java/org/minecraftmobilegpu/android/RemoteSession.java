package org.minecraftmobilegpu.android;

import org.minecraftmobilegpu.protocol.Wire;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Main-thread-owned input session, independent of Android and USB. */
public final class RemoteSession implements AutoCloseable {
    public interface Sink {
        boolean grabbing();
        void key(int key,int scan,int action,int modifiers);
        void button(int button,int action,int modifiers);
        void relative(float x,float y);
        void absolute(float normalizedX,float normalizedY);
        void scroll(float x,float y);
        void text(String text);
    }
    public interface Sender { void send(int type,byte[] payload); }
    private final Sink sink;
    private final Sender sender;
    private final Wire.Sequence incoming = new Wire.Sequence();
    private final Wire.InputState held = new Wire.InputState();
    private boolean active, closed;
    private int lastCapture=-1;
    public RemoteSession(Sink sink,Sender sender){this.sink=sink;this.sender=sender;}
    public boolean active(){return active&&!closed;}
    public void receive(byte[] data,int len) {
        if(closed) throw new IllegalStateException("closed");
        try {
            Wire.Record r=Wire.decode(data,len); incoming.accept(r.seq);
            if(!active){
                if(r.type!=Wire.HELLO) throw new IllegalArgumentException("HELLO first");
                sender.send(Wire.HELLO_ACK,r.payload);
                active=true;captureChanged();return;
            }
            switch(r.type){
                case Wire.KEY:case Wire.BUTTON:
                    held.accept(r); dispatch(r);break;
                case Wire.REL_MOUSE:case Wire.ABS_MOUSE:
                    captureChanged();
                    // A mode update may cross an in-flight mouse record. Never interpret
                    // absolute as relative (or vice versa); ignore the stale record.
                    if((r.type==Wire.REL_MOUSE)==sink.grabbing())dispatch(r);
                    break;
                case Wire.SCROLL:case Wire.TEXT:dispatch(r);break;
                case Wire.RELEASE_ALL:release();break;
                case Wire.PING:sender.send(Wire.PONG,r.payload);break;
                default:throw new IllegalArgumentException("wrong host-to-phone record");
            }
        }catch(RuntimeException e){close();throw e;}
    }
    public void captureChanged(){
        if(!active())return;
        int now=sink.grabbing()?1:0;
        if(now!=lastCapture){sender.send(Wire.CAPTURE_MODE,new byte[]{(byte)now});lastCapture=now;}
    }
    private void dispatch(Wire.Record r){
        ByteBuffer b=ByteBuffer.wrap(r.payload);
        switch(r.type){
            case Wire.KEY:
                int key=b.getShort()&65535,scan=b.getShort()&65535;
                sink.key(key,scan==65535?-1:scan,b.get()&255,b.get()&255);break;
            case Wire.BUTTON:sink.button(b.get()&255,b.get()&255,b.get()&255);break;
            case Wire.REL_MOUSE:sink.relative(b.getInt()/256f,b.getInt()/256f);break;
            case Wire.ABS_MOUSE:sink.absolute(b.getInt()/65535f,b.getInt()/65535f);break;
            case Wire.SCROLL:sink.scroll(b.getInt()/256f,b.getInt()/256f);break;
            case Wire.TEXT:sink.text(new String(r.payload,StandardCharsets.UTF_8));break;
            default:throw new IllegalArgumentException("not input");
        }
    }
    private void release(){
        RuntimeException first=null;
        for(Wire.Record r:held.releaseAll()){
            try{dispatch(r);}catch(RuntimeException e){if(first==null)first=e;}
        }
        if(first!=null)throw first;
    }
    @Override public void close(){if(!closed){closed=true;active=false;release();}}
}
