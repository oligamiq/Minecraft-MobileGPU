package mobilegpu.auth;

import java.io.IOException;
import java.net.URI;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;
import java.util.Objects;

/** One Android-local login attempt, never a proof of Minecraft ownership. */
public final class DeviceFlow {
    static final int MAX_CHALLENGE_SECONDS = 3600;
    private static final URI DEVICE_ENDPOINT = URI.create(
            "https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode");
    private static final URI TOKEN_ENDPOINT = URI.create(
            "https://login.microsoftonline.com/consumers/oauth2/v2.0/token");

    /** Must use an elapsed/monotonic time source such as Android elapsedRealtime(). */
    public interface Clock { long millis(); }

    /**
     * Android-local HTTPS form POST, parsed JSON object (including non-2xx OAuth errors).
     * Implementations must disable redirects, bound response sizes and timeouts, use
     * platform TLS validation, and never log forms, response bodies or exception details.
     */
    public interface Http {
        Map<String,Object> post(URI endpoint, Map<String,String> form) throws IOException;
    }

    /** Sanitized terminal error for an invalid or unsafe HTTP response. */
    public static final class HttpProtocolException extends IOException {
        private static final long serialVersionUID = 1L;
        public HttpProtocolException() { super("Invalid Microsoft authentication response"); }
    }

    public enum State { NEW, STARTING, WAITING, TOKENS_RECEIVED, DENIED, EXPIRED, CANCELLED, ERROR }

    /** Only these fields may be projected to the PC. */
    public static final class PublicChallenge {
        public final String userCode;
        public final URI verificationUri;
        public final int expiresInSeconds;
        PublicChallenge(String code, URI uri, int expiry) {
            userCode = code; verificationUri = uri; expiresInSeconds = expiry;
        }
    }

    /** Android account pipeline only. Deliberately not serializable. Never log. */
    public static final class LocalTokens {
        public final String accessToken, refreshToken;
        private LocalTokens(String access, String refresh) {
            this.accessToken = access; this.refreshToken = refresh;
        }
    }

    private final Clock clock;
    private final Http http;
    private final String clientId, scope;
    private final boolean registrationVerified;
    private State state = State.NEW;
    private String deviceCode;
    private long expiry, nextPoll, interval;
    private boolean requestInFlight;

    /**
     * registrationVerified must originate from reviewed, authorized app configuration.
     * It must never be a PC protocol field or a guessed upstream registration.
     */
    public DeviceFlow(Clock clock, Http http, String clientId, String scope, boolean registrationVerified) {
        this.clock = Objects.requireNonNull(clock);
        this.http = Objects.requireNonNull(http);
        this.clientId = Objects.requireNonNull(clientId);
        this.scope = Objects.requireNonNull(scope);
        this.registrationVerified = registrationVerified;
    }

    public synchronized State state() { return state; }

    public PublicChallenge start(boolean localUserOptIn) {
        long started;
        synchronized (this) {
            if (state != State.NEW || !localUserOptIn || !registrationVerified) return null;
            if (!clientId.matches("[a-fA-F0-9]{8}(-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12}")
                    || scope.trim().isEmpty()) {
                finish(State.ERROR);
                return null;
            }
            state = State.STARTING;
            started = clock.millis();
        }
        Map<String,Object> reply;
        try {
            reply = http.post(DEVICE_ENDPOINT, form("client_id",clientId,"scope",scope));
        } catch (IOException | RuntimeException e) {
            synchronized (this) { if (state == State.STARTING) finish(State.ERROR); }
            return null;
        }
        synchronized (this) {
            if (state != State.STARTING) return null;
            String device = value(reply,"device_code"), user = value(reply,"user_code");
            URI uri = verificationUri(value(reply,"verification_uri"));
            int expires = seconds(reply,"expires_in",-1);
            int pollInterval = seconds(reply,"interval",5);
            if (device == null || device.length() > 8192 || user == null
                    || !user.matches("[A-Za-z0-9-]{1,32}") || uri == null
                    || expires <= 0 || expires > MAX_CHALLENGE_SECONDS || pollInterval <= 0 || reply.containsKey("error")) {
                finish(State.ERROR); return null;
            }
            long now = clock.millis();
            expiry = started + expires * 1000L;
            long remaining = (expiry - now) / 1000L;
            if (remaining <= 0) { finish(State.EXPIRED); return null; }
            interval = pollInterval * 1000L;
            nextPoll = now + interval;
            deviceCode = device;
            state = State.WAITING;
            return new PublicChallenge(user,uri,(int)remaining);
        }
    }

    /** Returns tokens at most once, only to Android-local caller. Safe to call before poll due. */
    public LocalTokens poll() {
        String code;
        synchronized (this) {
            if (state != State.WAITING) return null;
            long now = clock.millis();
            if (now >= expiry) { finish(State.EXPIRED); return null; }
            if (requestInFlight || now < nextPoll) return null;
            requestInFlight = true;
            code = deviceCode;
        }
        Map<String,Object> reply;
        try {
            reply = http.post(TOKEN_ENDPOINT, form("client_id",clientId,
                    "grant_type","urn:ietf:params:oauth:grant-type:device_code","device_code",code));
        } catch (HttpProtocolException e) {
            synchronized (this) { requestInFlight = false; if (state == State.WAITING) finish(State.ERROR); }
            return null;
        } catch (IOException e) {
            synchronized (this) {
                requestInFlight = false;
                if (state == State.WAITING) {
                    long now = clock.millis();
                    if (now >= expiry) finish(State.EXPIRED);
                    else { interval = Math.min(interval * 2L, Integer.MAX_VALUE * 1000L); nextPoll = now + interval; }
                }
            }
            return null;
        } catch (RuntimeException e) {
            synchronized (this) { requestInFlight = false; if (state == State.WAITING) finish(State.ERROR); }
            return null;
        }
        synchronized (this) {
            requestInFlight = false;
            if (state != State.WAITING) return null;
            long now = clock.millis();
            if (now >= expiry) { finish(State.EXPIRED); return null; }
            String error = value(reply,"error");
            if ("authorization_pending".equals(error)) nextPoll = now + interval;
            else if ("slow_down".equals(error)) { interval += 5000L; nextPoll = now + interval; }
            else if ("authorization_declined".equals(error) || "access_denied".equals(error)) finish(State.DENIED);
            else if ("expired_token".equals(error)) finish(State.EXPIRED);
            else if (error != null || reply == null || reply.containsKey("error")) finish(State.ERROR);
            else {
                String access = value(reply,"access_token"), refresh = value(reply,"refresh_token");
                if (access == null || refresh == null) { finish(State.ERROR); return null; }
                finish(State.TOKENS_RECEIVED);
                return new LocalTokens(access,refresh);
            }
            return null;
        }
    }

    public synchronized void cancel() {
        if (state == State.NEW || state == State.STARTING || state == State.WAITING) finish(State.CANCELLED);
    }

    private void finish(State terminal) { deviceCode = null; state = terminal; }

    private static Map<String,String> form(String... pairs) {
        Map<String,String> result = new HashMap<>();
        for (int i=0; i<pairs.length; i+=2) result.put(pairs[i],pairs[i+1]);
        return Collections.unmodifiableMap(result);
    }

    private static String value(Map<String,Object> reply, String key) {
        if (reply == null) return null;
        Object raw = reply.get(key);
        return raw instanceof String && !((String)raw).trim().isEmpty() ? (String)raw : null;
    }

    private static int seconds(Map<String,Object> reply, String key, int fallback) {
        if (reply == null || !reply.containsKey(key)) return fallback;
        Object raw = reply.get(key);
        if (!(raw instanceof Number)) return -1;
        double n = ((Number)raw).doubleValue();
        return n > 0 && n <= Integer.MAX_VALUE && n == Math.floor(n) ? (int)n : -1;
    }

    /** Exact allowlist; no query, fragment, userinfo, arbitrary path or alternate port. */
    public static URI verificationUri(String raw) {
        if ("https://www.microsoft.com/link".equals(raw)
                || "https://microsoft.com/devicelogin".equals(raw)
                || "https://www.microsoft.com/devicelogin".equals(raw)) return URI.create(raw);
        return null;
    }
}
