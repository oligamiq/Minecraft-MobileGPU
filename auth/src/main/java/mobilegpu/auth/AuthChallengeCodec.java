package mobilegpu.auth;

import java.net.URI;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Proposed AUTH_CHALLENGE payload only; does not activate reserved protocol type. */
public final class AuthChallengeCodec {
    private AuthChallengeCodec() {}
    private static final int MAX_CODE=32, MAX_URI=128, MAX_PAYLOAD=8+MAX_CODE+MAX_URI;

    public static byte[] encode(DeviceFlow.PublicChallenge challenge) {
        if(challenge==null || !validCode(challenge.userCode)
                || challenge.verificationUri==null || challenge.expiresInSeconds<=0 || challenge.expiresInSeconds>DeviceFlow.MAX_CHALLENGE_SECONDS)
            throw invalid();
        String uri=challenge.verificationUri.toString();
        if(DeviceFlow.verificationUri(uri)==null) throw invalid();
        byte[] c=challenge.userCode.getBytes(StandardCharsets.US_ASCII);
        byte[] u=uri.getBytes(StandardCharsets.US_ASCII);
        return ByteBuffer.allocate(8+c.length+u.length)
                .putShort((short)c.length).put(c).putShort((short)u.length).put(u)
                .putInt(challenge.expiresInSeconds).array();
    }

    public static DeviceFlow.PublicChallenge decode(byte[] payload) {
        if(payload==null || payload.length<10 || payload.length>MAX_PAYLOAD) throw invalid();
        ByteBuffer b=ByteBuffer.wrap(payload);
        String code=text(b,MAX_CODE);
        String uriText=text(b,MAX_URI);
        if(b.remaining()!=4) throw invalid();
        int expiry=b.getInt();
        URI uri=DeviceFlow.verificationUri(uriText);
        if(!validCode(code) || uri==null || expiry<=0 || expiry>DeviceFlow.MAX_CHALLENGE_SECONDS) throw invalid();
        return new DeviceFlow.PublicChallenge(code,uri,expiry);
    }

    private static String text(ByteBuffer b,int max) {
        if(b.remaining()<2) throw invalid();
        int n=b.getShort()&0xffff;
        if(n<1 || n>max || b.remaining()<n) throw invalid();
        byte[] text=new byte[n]; b.get(text);
        for(byte c:text) if((c&0xff)>127) throw invalid();
        return new String(text,StandardCharsets.US_ASCII);
    }

    private static boolean validCode(String s) {return s!=null && s.matches("[A-Za-z0-9-]{1,32}");}
    private static IllegalArgumentException invalid() {
        return new IllegalArgumentException("Invalid public authentication challenge");
    }
}
