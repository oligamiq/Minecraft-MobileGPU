package mobilegpu.auth;

import java.io.IOException;
import java.net.URI;
import java.util.*;

public final class DeviceFlowTest {
    private static final class Clock implements DeviceFlow.Clock {
        long now;
        public long millis() { return now; }
    }
    private static final class HTTP implements DeviceFlow.Http {
        final Queue<Map<String, Object>> replies = new ArrayDeque<>();
        URI lastUri;
        Map<String, String> lastForm;
        int calls;
        boolean fail;
        boolean malformed;
        Runnable duringPost;
        public Map<String,Object> post(URI uri, Map<String,String> form) throws IOException {
            lastUri = uri; lastForm = form; calls++;
            if (duringPost != null) duringPost.run();
            if (fail) throw new IOException("private");
            if (malformed) throw new DeviceFlow.HttpProtocolException();
            return replies.remove();
        }
    }
    private static Map<String,Object> data(Object... keyValues) {
        Map<String,Object> result = new HashMap<>();
        for (int i=0; i<keyValues.length; i+=2) result.put((String)keyValues[i], keyValues[i+1]);
        return result;
    }
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    private static DeviceFlow flow(Clock clock, HTTP http, boolean verified) {
        return new DeviceFlow(clock, http, "00000000-0000-4000-8000-000000000001",
                "test_scope offline_access", verified);
    }
    private static Map<String,Object> challenge(String uri, int expiry) {
        return data("device_code","DEVICE_PRIVATE","user_code","ABCD-EFGH",
                "verification_uri",uri,"expires_in",expiry,"interval",5,
                "message","not sent to PC");
    }
    public static void main(String[] args) {
        Clock c = new Clock(); HTTP h = new HTTP();
        DeviceFlow f = flow(c,h,true);
        check(f.start(false) == null && h.calls == 0, "local opt-in required");
        check(flow(c,h,false).start(true) == null && h.calls == 0, "app registration must be verified");
        h.replies.add(challenge("https://www.microsoft.com/link",60));
        DeviceFlow.PublicChallenge p = f.start(true);
        check(p != null && p.userCode.equals("ABCD-EFGH") && p.expiresInSeconds==60, "public challenge");
        check(h.lastUri.toString().equals("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode"),"official start endpoint");
        check(h.lastForm.size()==2 && !h.lastForm.containsKey("device_code"),"minimal start form");
        check(f.start(true)==null && h.calls==1, "no overlapping login");
        c.now=4999; check(f.poll()==null && h.calls==1,"no early poll");
        h.replies.add(data("error","authorization_pending"));
        c.now=5000; check(f.poll()==null && h.calls==2,"pending");
        check(h.lastUri.toString().equals("https://login.microsoftonline.com/consumers/oauth2/v2.0/token"),"official token endpoint");
        check(h.lastForm.get("device_code").equals("DEVICE_PRIVATE"),"device code only goes to token endpoint");
        check(h.lastForm.get("grant_type").equals("urn:ietf:params:oauth:grant-type:device_code"),"device grant");
        h.replies.add(data("error","slow_down"));
        c.now=10000; f.poll(); c.now=19999; f.poll(); check(h.calls==3,"slow_down increases interval by five seconds");
        h.replies.add(data("access_token","ACCESS_PRIVATE","refresh_token","REFRESH_PRIVATE"));
        c.now=20000; DeviceFlow.LocalTokens t=f.poll();
        check(t!=null && t.accessToken.equals("ACCESS_PRIVATE") && t.refreshToken.equals("REFRESH_PRIVATE"),"successful local token result");
        check(f.state()==DeviceFlow.State.TOKENS_RECEIVED && f.poll()==null,"once only; not Minecraft ownership");
        for (String uri: new String[]{"https://www.microsoft.com.evil/link","https://www.microsoft.com/link?code=SECRET","http://www.microsoft.com/link","https://evil@www.microsoft.com/link"}) {
            DeviceFlow bad=flow(c,h,true); h.replies.add(challenge(uri,60));
            check(bad.start(true)==null && bad.state()==DeviceFlow.State.ERROR,"unsafe verification URI rejected");
        }
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",3601));
        check(f.start(true)==null && f.state()==DeviceFlow.State.ERROR,"overlong challenge expiry rejected");
        f=flow(c,h,true); h.replies.add(challenge("https://microsoft.com/devicelogin",5)); f.start(true);
        int n=h.calls; c.now+=5000; f.poll(); check(f.state()==DeviceFlow.State.EXPIRED && h.calls==n,"expiry before poll");
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        n=h.calls; f.cancel(); c.now+=5000; f.poll(); check(f.state()==DeviceFlow.State.CANCELLED && h.calls==n,"cancel stops polling");
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        h.replies.add(data("error","authorization_declined")); c.now+=5000; f.poll(); check(f.state()==DeviceFlow.State.DENIED,"denial terminal");
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        h.replies.add(data("error","expired_token")); c.now+=5000; f.poll(); check(f.state()==DeviceFlow.State.EXPIRED,"server expiry terminal");
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        c.now+=5000; h.fail=true; f.poll(); n=h.calls; c.now+=9999; f.poll(); check(h.calls==n,"network error backs off exponentially");
        h.fail=false; h.replies.add(data("access_token","ACCESS_PRIVATE")); c.now+=1; check(f.poll()==null && f.state()==DeviceFlow.State.ERROR,"missing refresh token cannot complete");
        f=flow(c,h,true); Map<String,Object> malformed=challenge("https://www.microsoft.com/link",60);
        malformed.put("error", 1);
        h.replies.add(malformed);
        check(f.start(true)==null && f.state()==DeviceFlow.State.ERROR,"mixed error with challenge rejected");
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60));
        final DeviceFlow starting=f; h.duringPost=starting::cancel;
        check(f.start(true)==null && f.state()==DeviceFlow.State.CANCELLED,"cancel during start discards challenge");
        h.duringPost=null;
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        final DeviceFlow polling=f; h.duringPost=polling::cancel;
        h.replies.add(data("access_token","ACCESS_PRIVATE","refresh_token","REFRESH_PRIVATE"));
        c.now+=5000;
        check(f.poll()==null && f.state()==DeviceFlow.State.CANCELLED,"cancel during poll discards tokens");
        h.duringPost=null;
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        h.duringPost=()-> c.now+=60000;
        h.replies.add(data("access_token","ACCESS_PRIVATE","refresh_token","REFRESH_PRIVATE"));
        c.now+=5000;
        check(f.poll()==null && f.state()==DeviceFlow.State.EXPIRED,"expire during poll discards tokens");
        h.duringPost=null;
        f=flow(c,h,true); h.replies.add(challenge("https://www.microsoft.com/link",60)); f.start(true);
        h.malformed=true; c.now+=5000; f.poll();
        check(f.state()==DeviceFlow.State.ERROR,"malformed HTTP response is terminal");
        h.malformed=false;
        System.out.println("DeviceFlowTest PASS");
    }
}
