package org.minecraftmobilegpu.protocol;

import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** MCPG v1 exact-transfer wire codec. No transport, authentication or UI. */
public final class Wire {
    private Wire() {}
    public static final int MAX_RECORD=16384, HEADER_SIZE=16, MAX_PAYLOAD=MAX_RECORD-HEADER_SIZE, MAX_FRAME=8*1024*1024;
    public static final int HELLO=1, HELLO_ACK=2, KEY=3, REL_MOUSE=4, ABS_MOUSE=5, BUTTON=6,
        SCROLL=7, TEXT=8, RELEASE_ALL=9, PING=10, PONG=11, CAPTURE_MODE=12, VIDEO_CONFIG=32, VIDEO_CHUNK=33,
        AUTH_REQUEST=0x30, AUTH_CHALLENGE=0x31, AUTH_STATE=0x32, AUTH_RESULT=0x33, AUTH_CANCEL=0x34, AUTH_CODE=0x35;
    private static final int MAGIC=0x4d435047;

    public static final class Record {
        public final int type;
        public final long seq;
        public final byte[] payload;
        public Record(int type,long seq,byte[] payload) { this.type=type; this.seq=seq; this.payload=payload.clone(); }
    }
    private static void require(boolean valid,String reason) {
        if(!valid) throw new IllegalArgumentException(reason);
    }
    private static int u8(byte x){return x & 255;}
    private static int u16(ByteBuffer p){return p.getShort() & 65535;}
    private static long u32(ByteBuffer p){return p.getInt() & 0xffffffffL;}
    private static boolean known(int t){return (t>=HELLO && t<=CAPTURE_MODE)||t==VIDEO_CONFIG||t==VIDEO_CHUNK||(t>=AUTH_REQUEST&&t<=AUTH_CODE);}
    public static byte[] encode(int type,long seq,byte[] payload) {
        require(seq>=0 && seq<=0xffffffffL,"sequence range");
        validate(type,payload);
        return ByteBuffer.allocate(16+payload.length).putInt(MAGIC).put((byte)1).put((byte)type)
            .putShort((short)0).putInt(payload.length).putInt((int)seq).put(payload).array();
    }
    public static Record decode(byte[] record){return decode(record,record.length);}
    public static Record decode(byte[] record,int length) {
        require(length>=16&&length<=MAX_RECORD&&length<=record.length,"record size");
        ByteBuffer b=ByteBuffer.wrap(record,0,length);
        require(b.getInt()==MAGIC&&u8(b.get())==1,"magic/version");
        int type=u8(b.get());
        require(known(type)&&b.getShort()==0,"unknown type/flags");
        long n=u32(b),seq=u32(b);
        require(n<=MAX_PAYLOAD&&n==length-16,"payload length");
        byte[] p=new byte[(int)n];b.get(p);validate(type,p);
        return new Record(type,seq,p);
    }
    /** Public challenge only, never OAuth device_code or credentials. */
    public static final class AuthChallenge {
        public final String userCode,verificationUri;
        public final int expiresInSeconds;
        private AuthChallenge(String code,String uri,int expiry){
            userCode=code;verificationUri=uri;expiresInSeconds=expiry;
        }
    }
    public static boolean authVerificationUri(String uri){
        return "https://www.microsoft.com/link".equals(uri)||"https://microsoft.com/devicelogin".equals(uri)||
               "https://www.microsoft.com/devicelogin".equals(uri);
    }
    private static void validateAuthChallenge(String code,String uri,int expiry){
        require(code!=null&&code.matches("[A-Za-z0-9-]{1,32}")&&authVerificationUri(uri)&&expiry>=1&&expiry<=3600,
            "auth challenge fields");
    }
    private static String authText(ByteBuffer b,int max){
        require(b.remaining()>=2,"auth challenge text length");
        int n=u16(b);require(n>=1&&n<=max&&b.remaining()>=n,"auth challenge text length");
        byte[] text=new byte[n];b.get(text);
        for(byte x:text)require(x>=0,"auth challenge ASCII");
        return new String(text,StandardCharsets.US_ASCII);
    }
    public static AuthChallenge decodeAuthChallenge(byte[] payload){
        require(payload!=null&&payload.length>=10&&payload.length<=8+32+128,"auth challenge length");
        ByteBuffer b=ByteBuffer.wrap(payload);
        String code=authText(b,32),uri=authText(b,128);
        require(b.remaining()==4,"auth challenge trailing/expiry");
        int expiry=b.getInt();validateAuthChallenge(code,uri,expiry);
        return new AuthChallenge(code,uri,expiry);
    }
    public static byte[] encodeAuthChallenge(String code,String uri,int expiry){
        validateAuthChallenge(code,uri,expiry);
        byte[] c=code.getBytes(StandardCharsets.US_ASCII),u=uri.getBytes(StandardCharsets.US_ASCII);
        return ByteBuffer.allocate(8+c.length+u.length).putShort((short)c.length).put(c)
            .putShort((short)u.length).put(u).putInt(expiry).array();
    }
    public static void validate(int type,byte[] payload) {
        int n=payload.length;
        ByteBuffer p=ByteBuffer.wrap(payload);
        require(n<=MAX_PAYLOAD&&known(type),"type/length");
        switch(type) {
            case HELLO:case HELLO_ACK:case PING:case PONG:case REL_MOUSE:case SCROLL:
                require(n==8,"fixed length");break;
            case KEY:
                require(n==8,"key length");
                int key=u16(p),code=u16(p);
                require(key>=32&&key<=348&&(code<=511||code==65535)&&u8(p.get())<=2&&u8(p.get())<=63&&p.getShort()==0,"key fields");
                break;
            case ABS_MOUSE:
                require(n==8&&u32(p)<=65535&&u32(p)<=65535,"absolute coordinates");break;
            case BUTTON:
                require(n==4&&u8(p.get())<=7&&u8(p.get())<=1&&u8(p.get())<=63&&p.get()==0,"button fields");break;
            case TEXT:
                require(n>=1&&n<=1024,"text length");
                try{
                    String s=StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPORT)
                        .onUnmappableCharacter(CodingErrorAction.REPORT).decode(p).toString();
                    for(int i=0;i<s.length();i++){char ch=s.charAt(i);require(!Character.isISOControl(ch)||ch=='\t'||ch=='\n',"text control");}
                }catch(CharacterCodingException e){throw new IllegalArgumentException("UTF-8",e);}
                break;
            case RELEASE_ALL:require(n==0,"release length");break;
            case AUTH_REQUEST:case AUTH_CANCEL:require(n==0,"auth empty payload");break;
            case AUTH_CHALLENGE:decodeAuthChallenge(payload);break;
            case AUTH_STATE:require(n==1&&u8(p.get())<=2,"auth state");break;
            case AUTH_RESULT:require(n==1&&u8(p.get())<=4,"auth result");break;
            case AUTH_CODE:
                require(n>=1&&n<=2048,"auth code length");
                for(byte c:payload)require(c>=0x21&&c<=0x7e&&c!='&'&&c!='#',"auth code character");
                break;
            case CAPTURE_MODE:require(n==1&&u8(p.get())<=1,"capture mode");break;
            case VIDEO_CONFIG:
                require(n>=8,"config length");
                int codec=u8(p.get());require((codec==1||codec==2)&&p.get()==0,"codec");
                int w=u16(p),h=u16(p),fps=u16(p);
                require(w>=1&&w<=4096&&h>=1&&h<=4096&&fps>=1&&fps<=240,"video geometry");break;
            case VIDEO_CHUNK:
                require(n>=25,"chunk length");
                p.getInt();long total=u32(p),offset=u32(p);long pts=p.getLong(),flags=u32(p);
                long end=offset+n-24;
                require(total>=1&&total<=MAX_FRAME&&offset<total&&end<=total&&pts>=0&&flags<=3&&(((flags&2)!=0)==(end==total)),"chunk geometry");
                break;
            default:throw new IllegalArgumentException("type");
        }
    }

    /** Independent instances for incoming/outgoing. Exhaustion means close, never wrap. */
    public static final class Sequence {
        private long next;
        public long next(){require(next<=0xffffffffL,"sequence exhausted");return next++;}
        public void accept(long seq){require(next<=0xffffffffL&&seq==next,"sequence mismatch/exhausted");next++;}
    }
    /** Local dispatch bookkeeping. RELEASE_ALL is handled by caller via releaseAll(). */
    public static final class InputState {
        private final SortedMap<Integer,Integer> keys=new TreeMap<>();
        private final SortedSet<Integer> buttons=new TreeSet<>();
        public void accept(Record r){
            validate(r.type,r.payload);ByteBuffer p=ByteBuffer.wrap(r.payload);
            if(r.type==KEY){
                int key=u16(p),code=u16(p),action=u8(p.get());
                if(action==0)keys.remove(key);else keys.put(key,code);
            }else if(r.type==BUTTON){
                int button=u8(p.get()),action=u8(p.get());
                if(action==0)buttons.remove(button);else buttons.add(button);
            }
        }
        public List<Record> releaseAll(){
            List<Record> releases=new ArrayList<>();
            for(Map.Entry<Integer,Integer> k:keys.entrySet()){
                releases.add(new Record(KEY,0,ByteBuffer.allocate(8).putShort(k.getKey().shortValue()).putShort(k.getValue().shortValue()).putInt(0).array()));
            }
            for(int button:buttons)releases.add(new Record(BUTTON,0,new byte[]{(byte)button,0,0,0}));
            keys.clear();buttons.clear();return releases;
        }
    }
    public static final class VideoFrame {
        public final long frameId,ptsUs;
        public final boolean key;
        public final byte[] data;
        private VideoFrame(long id,long pts,boolean key,byte[] data){this.frameId=id;this.ptsUs=pts;this.key=key;this.data=data;}
    }
    /** Bounded single frame; reset on disconnect or reconfiguration. */
    public static final class VideoAssembler {
        private long id,pts;
        private boolean key;
        private byte[] data;
        private int used;
        public void reset(){data=null;used=0;}
        public VideoFrame accept(Record r){
            try{
                require(r.type==VIDEO_CHUNK,"not video chunk");validate(r.type,r.payload);
                ByteBuffer p=ByteBuffer.wrap(r.payload);long fid=u32(p);int total=(int)u32(p),off=(int)u32(p);
                long ts=p.getLong();int flags=p.getInt();boolean isKey=(flags&1)!=0;
                if(data==null){require(off==0,"first chunk offset");id=fid;pts=ts;key=isKey;data=new byte[total];}
                require(id==fid&&pts==ts&&key==isKey&&data.length==total&&used==off,"chunk continuity");
                int n=p.remaining();p.get(data,used,n);used+=n;
                if((flags&2)==0)return null;
                VideoFrame f=new VideoFrame(id,pts,key,data);reset();return f;
            }catch(IllegalArgumentException e){reset();throw e;}
        }
    }
}
