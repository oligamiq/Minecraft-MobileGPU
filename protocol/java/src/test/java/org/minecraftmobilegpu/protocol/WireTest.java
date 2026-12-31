package org.minecraftmobilegpu.protocol;
import java.util.*;
import java.nio.*;
public final class WireTest {
 static void check(boolean v){if(!v)throw new AssertionError();}
 static void reject(Runnable r){try{r.run();throw new AssertionError("accepted malformed record");}catch(IllegalArgumentException e){}}
 static byte[] key(int action){return new byte[]{0,65,0,30,(byte)action,1,0,0};}
 static byte[] chunk(int id,int total,int off,int flags,byte... data){return ByteBuffer.allocate(24+data.length).putInt(id).putInt(total).putInt(off).putLong(42).putInt(flags).put(data).array();}
 static String hex(byte[] b){StringBuilder s=new StringBuilder();for(byte x:b)s.append(String.format("%02x",x&255));return s.toString();}
 public static void main(String[] args){
  byte[] hello=Wire.encode(Wire.HELLO,0,new byte[]{0,1,2,3,4,5,6,7});
  check(hex(hello).equals("4d4350470101000000000008000000000001020304050607"));
  check(Wire.decode(hello).seq==0);
  byte[] bad=hello.clone();bad[4]=2;reject(()->Wire.decode(bad));
  reject(()->Wire.decode(Arrays.copyOf(hello,hello.length-1)));
  reject(()->Wire.decode(Arrays.copyOf(hello,hello.length+1)));
  reject(()->Wire.encode(0x35,0,new byte[0]));
  check(Wire.decode(Wire.encode(0x30,0,new byte[0])).type==0x30);
  reject(()->Wire.encode(Wire.TEXT,0,new byte[]{(byte)0xc0,(byte)0x80}));
  reject(()->Wire.encode(Wire.TEXT,0,new byte[]{0}));
  reject(()->Wire.encode(Wire.KEY,0,key(3)));
  reject(()->Wire.encode(Wire.ABS_MOUSE,0,new byte[]{0,1,0,0,0,0,0,0}));
  byte[] cfg=new byte[Wire.MAX_PAYLOAD];cfg[0]=1;cfg[2]=1;cfg[4]=1;cfg[7]=60;
  check(Wire.encode(Wire.VIDEO_CONFIG,0,cfg).length==16384);
  reject(()->Wire.encode(Wire.VIDEO_CONFIG,0,Arrays.copyOf(cfg,cfg.length+1)));
  Wire.Sequence sq=new Wire.Sequence();sq.accept(0);reject(()->sq.accept(0));sq.accept(1);
  Wire.Sequence tx=new Wire.Sequence();check(tx.next()==0&&tx.next()==1);
  Wire.InputState input=new Wire.InputState();
  input.accept(Wire.decode(Wire.encode(Wire.KEY,0,key(1))));
  input.accept(Wire.decode(Wire.encode(Wire.KEY,1,key(2))));
  input.accept(Wire.decode(Wire.encode(Wire.BUTTON,2,new byte[]{1,1,0,0})));
  List<Wire.Record> released=input.releaseAll();check(released.size()==2&&released.get(0).payload[4]==0&&released.get(0).payload[3]==30&&released.get(1).payload[1]==0);
  check(input.releaseAll().isEmpty());
  reject(()->Wire.encode(Wire.VIDEO_CHUNK,0,chunk(1,3,0,2,(byte)1)));
  reject(()->Wire.encode(Wire.VIDEO_CHUNK,0,chunk(1,3,0,0)));
  Wire.VideoAssembler a=new Wire.VideoAssembler();
  check(a.accept(Wire.decode(Wire.encode(Wire.VIDEO_CHUNK,0,chunk(1,3,0,1,(byte)1))))==null);
  reject(()->a.accept(Wire.decode(Wire.encode(Wire.VIDEO_CHUNK,1,chunk(1,3,2,3,(byte)3)))));
  a.reset();
  check(a.accept(Wire.decode(Wire.encode(Wire.VIDEO_CHUNK,0,chunk(1,3,0,1,(byte)1))))==null);
  check(Arrays.equals(a.accept(Wire.decode(Wire.encode(Wire.VIDEO_CHUNK,1,chunk(1,3,1,3,(byte)2,(byte)3)))).data,new byte[]{1,2,3}));
  // Independent deterministic corpus covering every type and uint32 high bit.
  int[] types={Wire.HELLO,Wire.HELLO_ACK,Wire.KEY,Wire.REL_MOUSE,Wire.ABS_MOUSE,Wire.BUTTON,Wire.SCROLL,Wire.TEXT,
    Wire.RELEASE_ALL,Wire.PING,Wire.PONG,Wire.CAPTURE_MODE,Wire.VIDEO_CONFIG,Wire.VIDEO_CHUNK};
  byte[][] payloads={new byte[8],new byte[8],key(1),new byte[]{-1,-1,-1,-1,0,0,1,0},
    new byte[]{0,0,-1,-1,0,0,0,0},new byte[]{7,1,63,0},new byte[]{0,0,1,0,-1,-1,-1,0},
    new byte[]{(byte)0xf0,(byte)0x9f,(byte)0x99,(byte)0x82,10},new byte[0],new byte[8],new byte[8],new byte[]{1},
    new byte[]{2,0,1,0,1,0,0,60,7},chunk(7,2,0,3,(byte)4,(byte)5)};
  System.out.println(hex(hello));
  for(int i=0;i<types.length;i++){
    byte[] wire=Wire.encode(types[i],0x80000000L+i,payloads[i]);
    Wire.Record decoded=Wire.decode(wire);
    check(decoded.type==types[i]&&decoded.seq==0x80000000L+i&&Arrays.equals(decoded.payload,payloads[i]));
    System.out.println(hex(wire));
  }
  byte[] flags=hello.clone();flags[7]=1;reject(()->Wire.decode(flags));
  byte[] length=hello.clone();length[8]=(byte)0x80;reject(()->Wire.decode(length));
  reject(()->Wire.encode(Wire.PING,0,new byte[7]));
  reject(()->Wire.encode(Wire.BUTTON,0,new byte[]{8,1,0,0}));
  reject(()->Wire.encode(Wire.KEY,0,new byte[]{0,65,2,0,1,0,0,0}));
  reject(()->Wire.encode(Wire.TEXT,0,new byte[]{(byte)0xed,(byte)0xa0,(byte)0x80}));
  reject(()->Wire.encode(Wire.TEXT,0,new byte[]{(byte)0xc2,(byte)0x80}));
  reject(()->Wire.encode(Wire.CAPTURE_MODE,0,new byte[]{2}));
  reject(()->Wire.encode(Wire.VIDEO_CONFIG,0,new byte[]{1,0,0,0,1,0,0,60}));
  reject(()->Wire.encode(Wire.VIDEO_CHUNK,0,chunk(1,Wire.MAX_FRAME+1,0,0,(byte)1)));
  check(Wire.decode(Wire.encode(Wire.PING,0xffffffffL,new byte[8])).seq==0xffffffffL);
  reject(()->Wire.encode(Wire.PING,0x100000000L,new byte[8]));
  byte[] challenge=Wire.encodeAuthChallenge("AB-12","https://www.microsoft.com/link",3600);
  Wire.AuthChallenge decodedAuth=Wire.decodeAuthChallenge(challenge);
  check(decodedAuth.userCode.equals("AB-12")&&decodedAuth.expiresInSeconds==3600);
  int[] at={Wire.AUTH_REQUEST,Wire.AUTH_CHALLENGE,Wire.AUTH_STATE,Wire.AUTH_RESULT,Wire.AUTH_CANCEL};
  byte[][] ap={new byte[0],challenge,new byte[]{2},new byte[]{0},new byte[0]};
  for(int i=0;i<at.length;++i)System.out.println(hex(Wire.encode(at[i],i,ap[i])));
  reject(()->Wire.encodeAuthChallenge("bad code","https://www.microsoft.com/link",1));
  reject(()->Wire.encodeAuthChallenge("OK","https://www.microsoft.com/link?x=1",1));
  reject(()->Wire.encodeAuthChallenge("OK","https://www.microsoft.com/link",3601));
  reject(()->Wire.encodeAuthChallenge("OK","http://www.microsoft.com/link",1));
  byte[] invalidExpiry=challenge.clone();invalidExpiry[invalidExpiry.length-1]=0x11;
  reject(()->Wire.encode(Wire.AUTH_CHALLENGE,0,invalidExpiry));
  byte[] invalidAscii=challenge.clone();invalidAscii[2]=(byte)0xff;reject(()->Wire.decodeAuthChallenge(invalidAscii));
  reject(()->Wire.decodeAuthChallenge(Arrays.copyOf(challenge,challenge.length+1)));
  reject(()->Wire.encode(Wire.AUTH_REQUEST,0,new byte[]{1}));reject(()->Wire.encode(Wire.AUTH_CANCEL,0,new byte[]{1}));
  reject(()->Wire.encode(Wire.AUTH_STATE,0,new byte[]{3}));reject(()->Wire.encode(Wire.AUTH_RESULT,0,new byte[]{5}));
  for(int t=0x35;t<=0x3f;t++){final int type=t;reject(()->Wire.encode(type,0,new byte[0]));}
  System.out.println("PASS java");
 }
}
