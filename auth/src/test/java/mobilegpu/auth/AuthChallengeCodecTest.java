package mobilegpu.auth;
import java.util.*;
import java.nio.charset.StandardCharsets;
import java.nio.ByteBuffer;

public final class AuthChallengeCodecTest {
    private static void check(boolean x,String msg) {if(!x) throw new AssertionError(msg);}
    private static void reject(byte[] bytes) {
        try {AuthChallengeCodec.decode(bytes);throw new AssertionError("invalid challenge accepted");}
        catch(IllegalArgumentException expected) {}
    }
    private static byte[] record(String code,String uri,int expiry) {
        byte[] c=code.getBytes(StandardCharsets.US_ASCII), u=uri.getBytes(StandardCharsets.US_ASCII);
        return ByteBuffer.allocate(8+c.length+u.length).putShort((short)c.length).put(c).putShort((short)u.length).put(u).putInt(expiry).array();
    }
    public static void main(String[] args) {
        byte[] vector=record("ABCD-EFGH","https://www.microsoft.com/link",900);
        DeviceFlow.PublicChallenge decoded=AuthChallengeCodec.decode(vector);
        check(decoded.userCode.equals("ABCD-EFGH") && decoded.verificationUri.toString().equals("https://www.microsoft.com/link") && decoded.expiresInSeconds==900,"fixture fields");
        check(Arrays.equals(vector,AuthChallengeCodec.encode(decoded)),"roundtrip vector");
        for(int i=0;i<vector.length;i++) reject(Arrays.copyOf(vector,i));
        reject(Arrays.copyOf(vector,vector.length+1));
        reject(record("A B","https://www.microsoft.com/link",900));
        reject(record("A","https://www.microsoft.com/link?pass=secret",900));
        reject(record("A","https://www.microsoft.com.evil/link",900));
        reject(record("A","https://evil@www.microsoft.com/link",900));
        reject(record("A","https://www.microsoft.com:443/link",900));
        reject(record("A","https://www.microsoft.com/link",0));
        reject(record("A","https://www.microsoft.com/link",-1));
        reject(record("A","https://www.microsoft.com/link",3601));
        byte[] nonascii=vector.clone(); nonascii[2]=(byte)0xff; reject(nonascii);
        System.out.println("AuthChallengeCodecTest PASS");
    }
}
