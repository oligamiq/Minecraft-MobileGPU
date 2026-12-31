package mobilegpu.auth;

import javax.net.ssl.HttpsURLConnection;
import java.io.*;
import java.net.URI;
import java.net.URL;
import java.net.URLEncoder;
import java.nio.ByteBuffer;
import java.nio.charset.CodingErrorAction;
import java.nio.charset.StandardCharsets;
import java.util.Map;
import java.util.Objects;

/** Exact Microsoft HTTPS form transport. No external endpoint or TLS overrides. */
final class HttpsDeviceFlowHttp implements DeviceFlow.Http, AutoCloseable {
    private static final String BASE="https://login.microsoftonline.com/consumers/oauth2/v2.0/";
    private static final String DEVICE=BASE+"devicecode", TOKEN=BASE+"token";
    private static final String GRANT="urn:ietf:params:oauth:grant-type:device_code";
    private static final int MAX_RESPONSE=65536, MAX_FORM=16384, TIMEOUT_MS=10000;

    interface Connections { HttpsURLConnection open(URL url) throws IOException; }
    interface Decoder { Map<String,Object> decode(String json) throws IOException; }
    private final Connections connections;
    private final Decoder decoder;
    private HttpsURLConnection active;
    private boolean closed, inFlight;

    HttpsDeviceFlowHttp(Connections connections, Decoder decoder) {
        this.connections=Objects.requireNonNull(connections);
        this.decoder=Objects.requireNonNull(decoder);
    }

    @Override public Map<String,Object> post(URI uri, Map<String,String> form) throws IOException {
        HttpsURLConnection conn=null;
        boolean ownsRequest=false;
        try {
            byte[] body=encode(uri,form);
            synchronized(this) {
                if(closed || inFlight) throw new IOException("Authentication transport unavailable");
                inFlight=true;
                ownsRequest=true;
            }
            conn=connections.open(uri.toURL());
            synchronized(this) {
                if(closed) throw new IOException("Authentication transport cancelled");
                active=conn;
            }
            conn.setInstanceFollowRedirects(false);
            conn.setUseCaches(false);
            conn.setConnectTimeout(TIMEOUT_MS);
            conn.setReadTimeout(TIMEOUT_MS);
            conn.setRequestMethod("POST");
            conn.setRequestProperty("Content-Type","application/x-www-form-urlencoded; charset=UTF-8");
            conn.setRequestProperty("Accept","application/json");
            conn.setDoInput(true);
            conn.setDoOutput(true);
            conn.setFixedLengthStreamingMode(body.length);
            try(OutputStream out=conn.getOutputStream()) {out.write(body);}
            int status=conn.getResponseCode();
            boolean success=status>=200 && status<300;
            // Microsoft returns ordinary OAuth errors as 4xx. Never follow a redirect or parse 5xx.
            if(status>=500) throw new IOException("Authentication service unavailable");
            if(!success && status<400) throw new DeviceFlow.HttpProtocolException();
            Map<String,Object> result;
            try(InputStream in=success?conn.getInputStream():conn.getErrorStream()) {
                String json=read(in);
                try { result=decoder.decode(json); }
                catch(IOException | RuntimeException e) { throw new DeviceFlow.HttpProtocolException(); }
            }
            if(result==null || (!success && !(result.get("error") instanceof String)))
                throw new DeviceFlow.HttpProtocolException();
            synchronized(this) {
                if(closed) throw new IOException("Authentication transport cancelled");
            }
            return result;
        } catch(DeviceFlow.HttpProtocolException e) {
            throw new DeviceFlow.HttpProtocolException();
        } catch(IOException | RuntimeException e) {
            // Do not propagate raw URLs, provider responses, form fields, or exception cause.
            throw new IOException("Microsoft authentication transport failed");
        } finally {
            if(conn!=null) {
                try { conn.disconnect(); } catch(RuntimeException ignored) { /* no diagnostics */ }
            }
            if(ownsRequest) synchronized(this) { active=null; inFlight=false; }
        }
    }

    /** The coordinator closes this attempt on local cancellation or USB loss. */
    @Override public void close() {
        HttpsURLConnection conn;
        synchronized(this) {
            closed=true;
            conn=active;
        }
        if(conn!=null) {
            try {conn.disconnect();} catch(RuntimeException ignored) { /* no diagnostics */ }
        }
    }

    private static byte[] encode(URI uri, Map<String,String> form) throws IOException {
        String endpoint=uri==null?"":uri.toString();
        String[] fields;
        if(DEVICE.equals(endpoint)) fields=new String[]{"client_id","scope"};
        else if(TOKEN.equals(endpoint)) fields=new String[]{"client_id","grant_type","device_code"};
        else throw new IOException("Invalid authentication endpoint");
        if(form==null || form.size()!=fields.length
                || (TOKEN.equals(endpoint) && !GRANT.equals(form.get("grant_type"))))
            throw new IOException("Invalid authentication form");
        StringBuilder encoded=new StringBuilder();
        for(String field:fields) {
            String value=form.get(field);
            if(value==null || value.isEmpty() || value.length()>MAX_FORM) throw new IOException("Invalid authentication field");
            if(encoded.length()>0) encoded.append('&');
            encoded.append(field).append('=').append(URLEncoder.encode(value,"UTF-8"));
            if(encoded.length()>MAX_FORM) throw new IOException("Authentication form exceeds bound");
        }
        return encoded.toString().getBytes(StandardCharsets.UTF_8);
    }

    private static String read(InputStream in) throws IOException {
        if(in==null) throw new DeviceFlow.HttpProtocolException();
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        byte[] bytes=new byte[4096];
        while(true) {
            int n=in.read(bytes);
            if(n<0) break;
            if(n==0 || out.size()>MAX_RESPONSE-n) throw new DeviceFlow.HttpProtocolException();
            out.write(bytes,0,n);
        }
        try {
            return StandardCharsets.UTF_8.newDecoder()
                    .onMalformedInput(CodingErrorAction.REPORT)
                    .onUnmappableCharacter(CodingErrorAction.REPORT)
                    .decode(ByteBuffer.wrap(out.toByteArray())).toString();
        } catch(java.nio.charset.CharacterCodingException e) {
            throw new DeviceFlow.HttpProtocolException();
        }
    }
}
