package org.minecraftmobilegpu.android;
import org.minecraftmobilegpu.protocol.Wire;
import java.nio.ByteBuffer;
import java.util.*;

public final class RemoteSessionTest {
    static void check(boolean b) { if(!b) throw new AssertionError(); }
    static class Sink implements RemoteSession.Sink {
        final List<String> events=new ArrayList<>();
        boolean grabbed;
        public boolean grabbing(){return grabbed;}
        public void key(int k,int s,int a,int m){events.add("k:"+k+":"+s+":"+a+":"+m);}
        public void button(int b,int a,int m){events.add("b:"+b+":"+a+":"+m);}
        public void relative(float x,float y){events.add("r:"+x+":"+y);}
        public void absolute(float x,float y){events.add("a:"+x+":"+y);}
        public void scroll(float x,float y){events.add("s:"+x+":"+y);}
        public void text(String s){events.add("t:"+s);}
    }
    static byte[] key(int k,int s,int a,int m){return ByteBuffer.allocate(8).putShort((short)k).putShort((short)s).put((byte)a).put((byte)m).putShort((short)0).array();}
    static byte[] vec(int x,int y){return ByteBuffer.allocate(8).putInt(x).putInt(y).array();}
    static byte[] rec(int t,long seq,byte[] p){return Wire.encode(t,seq,p);}
    public static void main(String[] args) {
        Sink sink=new Sink(); List<Wire.Record> tx=new ArrayList<>();
        RemoteSession s=new RemoteSession(sink,(t,p)->tx.add(new Wire.Record(t,tx.size(),p)));
        byte[] nonce={1,2,3,4,5,6,7,8};
        s.receive(rec(Wire.HELLO,0,nonce),24);
        check(tx.size()==2 && tx.get(0).type==Wire.HELLO_ACK && Arrays.equals(tx.get(0).payload,nonce) && tx.get(1).type==Wire.CAPTURE_MODE && tx.get(1).payload[0]==0);
        s.receive(rec(Wire.KEY,1,key(340,42,1,1)),24);
        s.receive(rec(Wire.KEY,2,key(340,42,2,1)),24);
        s.receive(rec(Wire.BUTTON,3,new byte[]{0,1,1,0}),20);
        s.receive(rec(Wire.ABS_MOUSE,4,vec(65535,0)),24);
        s.receive(rec(Wire.REL_MOUSE,5,vec(256,256)),24); // stale mode: ignore
        sink.grabbed=true; s.captureChanged();
        check(tx.get(2).payload[0]==1);
        s.receive(rec(Wire.REL_MOUSE,6,vec(256,-128)),24);
        s.receive(rec(Wire.SCROLL,7,vec(0,512)),24);
        byte[] text=rec(Wire.TEXT,8,"hello 🌸".getBytes(java.nio.charset.StandardCharsets.UTF_8));
        s.receive(text,text.length);
        s.receive(rec(Wire.PING,9,nonce),24);
        check(tx.get(3).type==Wire.PONG && Arrays.equals(tx.get(3).payload,nonce));
        try {s.receive(rec(Wire.KEY,11,key(65,30,1,1)),24);throw new AssertionError();}catch(IllegalArgumentException expected){}
        check(sink.events.equals(Arrays.asList("k:340:42:1:1","k:340:42:2:1","b:0:1:1","a:1.0:0.0","r:1.0:-0.5","s:0.0:2.0","t:hello 🌸","k:340:42:0:0","b:0:0:0")));
        s.close(); check(sink.events.size()==9);
        Sink bad=new Sink();
        RemoteSession unstarted=new RemoteSession(bad,(t,p)->{});
        try{unstarted.receive(rec(Wire.KEY,0,key(65,30,1,0)),24);throw new AssertionError();}catch(IllegalArgumentException expected){}
        check(bad.events.isEmpty());
        System.out.println("RemoteSessionTest PASS");
    }
}
