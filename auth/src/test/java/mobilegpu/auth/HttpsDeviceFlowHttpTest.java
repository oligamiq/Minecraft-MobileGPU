package mobilegpu.auth;

import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLPeerUnverifiedException;
import java.io.*;
import java.net.*;
import java.security.cert.Certificate;
import java.nio.charset.StandardCharsets;
import java.util.*;

public final class HttpsDeviceFlowHttpTest {
    private static final URI DEVICE=URI.create("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode");
    private static final URI TOKEN=URI.create("https://login.microsoftonline.com/consumers/oauth2/v2.0/token");
    private static final class Fake extends HttpsURLConnection {
        int status=200;
        byte[] reply="{\"ok\":true}".getBytes(StandardCharsets.UTF_8);
        ByteArrayOutputStream sent=new ByteArrayOutputStream();
        boolean disconnected;
        Fake() throws Exception { super(DEVICE.toURL()); }
        public void connect() {}
        public void disconnect() { disconnected=true; }
        public boolean usingProxy() { return false; }
        public int getResponseCode() {return status;}
        public InputStream getInputStream() {return new ByteArrayInputStream(reply);}
        public InputStream getErrorStream() {return new ByteArrayInputStream(reply);}
        public OutputStream getOutputStream() {return sent;}
        public String getCipherSuite() {return null;}
        public Certificate[] getLocalCertificates() {return null;}
        public Certificate[] getServerCertificates() throws SSLPeerUnverifiedException {return null;}
    }

    private static void check(boolean x,String message) {
        if(!x) throw new AssertionError(message);
    }
    private static Map<String,String> map(String... p) {
        Map<String,String> out=new LinkedHashMap<>();
        for(int i=0;i<p.length;i+=2) out.put(p[i],p[i+1]);
        return out;
    }
    private static void rejects(IoOp op,String message) {
        try { op.run(); throw new AssertionError(message); }
        catch(IOException e) {check(e.getCause()==null && !e.getMessage().contains("PRIVATE"),"sanitized exception");}
    }
    private interface IoOp {void run() throws IOException;}
    public static void main(String[] args) throws Exception {
        Fake f=new Fake(); int[] opens={0};
        HttpsDeviceFlowHttp h=new HttpsDeviceFlowHttp(url->{opens[0]++; return f;},
                json->{check(json.equals("{\"ok\":true}"),"strict UTF-8 read"); return Collections.singletonMap("device_code","PRIVATE");});
        Map<String,String> start=map("client_id","abc","scope","x y+&=é");
        check(h.post(DEVICE,start).get("device_code").equals("PRIVATE"),"parsed response");
        check(f.sent.toString("UTF-8").equals("client_id=abc&scope=x+y%2B%26%3D%C3%A9"),"form URL encoding");
        check(f.getRequestMethod().equals("POST") && f.getDoOutput() && f.getDoInput() && !f.getUseCaches() && !f.getInstanceFollowRedirects(),"HTTPS fixed policy");
        check(f.getConnectTimeout()>0 && f.getReadTimeout()>0 && f.disconnected,"bounded timeout/close");
        check("application/x-www-form-urlencoded; charset=UTF-8".equals(f.getRequestProperty("Content-Type")),"content type");
        rejects(()->h.post(URI.create("https://login.microsoftonline.com.evil/consumers/oauth2/v2.0/devicecode"),start),"host rejected");
        rejects(()->h.post(URI.create(DEVICE+"?secret=PRIVATE"),start),"query rejected");
        rejects(()->h.post(DEVICE,map("client_id","abc","scope","x","password","PRIVATE")),"extra field rejected");
        check(opens[0]==1,"invalid request never opens");
        Fake redirect=new Fake(); redirect.status=302;
        HttpsDeviceFlowHttp r=new HttpsDeviceFlowHttp(url->redirect,json->{throw new AssertionError("redirect not parsed");});
        rejects(()->r.post(DEVICE,start),"redirect rejected");
        check(redirect.disconnected,"redirect disconnected");
        Fake denied=new Fake(); denied.status=400;
        HttpsDeviceFlowHttp d=new HttpsDeviceFlowHttp(url->denied,json->Collections.singletonMap("error","authorization_pending"));
        check("authorization_pending".equals(d.post(TOKEN,map("client_id","abc","grant_type","urn:ietf:params:oauth:grant-type:device_code","device_code","PRIVATE")).get("error")),"OAuth error body handled");
        Fake huge=new Fake(); huge.reply=new byte[65537];
        HttpsDeviceFlowHttp b=new HttpsDeviceFlowHttp(url->huge,json->{throw new AssertionError("oversize never parsed");});
        rejects(()->b.post(DEVICE,start),"oversize response rejected");
        check(huge.disconnected,"oversize disconnected");
        Fake invalid=new Fake(); invalid.reply=new byte[]{(byte)0xc3,0x28};
        HttpsDeviceFlowHttp enc=new HttpsDeviceFlowHttp(url->invalid,json->{throw new AssertionError("invalid UTF-8 never parsed");});
        rejects(()->enc.post(DEVICE,start),"invalid UTF8 rejected");
        Fake parser=new Fake();
        HttpsDeviceFlowHttp p=new HttpsDeviceFlowHttp(url->parser,json->{throw new IOException("PRIVATE");});
        rejects(()->p.post(DEVICE,start),"parsing failure sanitized");
        check(parser.disconnected,"parser error disconnects");
        Fake badError=new Fake(); badError.status=400;
        HttpsDeviceFlowHttp o=new HttpsDeviceFlowHttp(url->badError,json->Collections.singletonMap("access_token","PRIVATE"));
        rejects(()->o.post(DEVICE,start),"non-2xx token cannot be success");
        System.out.println("HttpsDeviceFlowHttpTest PASS");
    }
}
