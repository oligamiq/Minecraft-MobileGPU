package mobilegpu.auth;

import org.json.JSONObject;
import org.json.JSONTokener;
import org.json.JSONException;
import javax.net.ssl.HttpsURLConnection;
import java.io.IOException;
import java.util.HashMap;
import java.util.Map;

/** Android-specific adapter, created only for a reviewed/authorized registration. */
public final class AndroidDeviceFlowHttp implements DeviceFlow.Http, AutoCloseable {
    private final HttpsDeviceFlowHttp transport;

    public AndroidDeviceFlowHttp(boolean registrationVerified) {
        if (!registrationVerified) throw new IllegalStateException("Microsoft application registration not verified");
        // Keep default Android TLS certificate and hostname validation. No redirects.
        transport=new HttpsDeviceFlowHttp(url -> (HttpsURLConnection)url.openConnection(),
                AndroidDeviceFlowHttp::decode);
    }

    @Override public Map<String,Object> post(java.net.URI endpoint, Map<String,String> form) throws IOException {
        return transport.post(endpoint,form);
    }

    @Override public void close() {transport.close();}

    private static Map<String,Object> decode(String json) throws IOException {
        try {
            JSONTokener tokener=new JSONTokener(json);
            Object raw=tokener.nextValue();
            if(!(raw instanceof JSONObject) || tokener.nextClean()!=0)
                throw new IOException("Invalid Microsoft authentication response");
            JSONObject object=(JSONObject)raw;
            // Project just the known response fields; never relay server message/description.
            String[] keys={"error","device_code","user_code","verification_uri",
                    "expires_in","interval","access_token","refresh_token"};
            Map<String,Object> response=new HashMap<>();
            for(String key:keys) if(object.has(key)) response.put(key,object.opt(key));
            return response;
        } catch(JSONException | RuntimeException e) {
            throw new IOException("Invalid Microsoft authentication response");
        }
    }
}
