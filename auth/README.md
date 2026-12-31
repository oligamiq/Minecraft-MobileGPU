# PC browser authentication (Android-local OAuth state)

## Status / release gate

This module is a Java 8 device-authorization state machine, Android HTTPS
backend, and proposed Amethyst logging-redaction patch. It is **not yet a working Minecraft login
provider**. The tests use a fake HTTP responder and monotonic clock, not
Microsoft accounts or network requests. The remote session must keep login
disabled until the following prerequisites are verified by the app owner:

1. An app registration the project is authorized to use, with personal
   Microsoft accounts and public-client device authorization enabled.
2. The registration, requested scopes, token audience/ticket format and any
   Xbox/Minecraft developer/API access are approved for the XBL and Minecraft
   service chain. A generic Microsoft OAuth token is not a Minecraft token.
3. Correct refresh handling for the same provider, account migration/storage,
   and end-to-end entitlement verification on an owner-authorized real test.

No registration or client ID is supplied by this module; the fake test ID and
fake scopes are deliberately unusable. Do not use a borrowed client ID or
assume compatibility with Amethyst's legacy ID. The registrationVerified
constructor argument is a trusted Android build/configuration gate, not a user
or remote-PC-supplied value. Keep it false until prerequisites above are met.
Do not use WebView as a fallback.

## Device flow

Use the Microsoft identity platform consumers authority for personal accounts.
Android starts one attempt only in response to a local explicit sign-in action,
after approving that USB session. It POSTs the configured client ID and scopes
to the fixed Microsoft devicecode endpoint. It retains the received device code
strictly in memory in Android, and emits only a PublicChallenge: user code,
allowlisted verification URI, relative expiry seconds. The PC presents the
code and expiry and offers a user-clicked link to its normal system browser.
The user enters credentials solely at Microsoft's browser page and should
match the code on both devices. Never accept a PC-supplied redirect or sign-in
URL. Do not relay the provider's arbitrary message, response or complete URI.

Android polls the fixed token endpoint with the same client ID and device code.
Use elapsedRealtime() for Clock, on a background executor. Invoke poll
periodically on the same attempt; the state machine throttles to the returned
interval, increases it by five seconds for slow_down, backs off on I/O error,
and ends on expiry, denial, malformed or unexpected provider responses. It
returns local tokens once; this signifies only Microsoft token receipt. On
activity/session stop, USB loss, expiry or user cancellation, call cancel and
discard any published code, pending result and callbacks for the old attempt.
The controller must use an attempt identity/generation to prevent an already
returned result from being applied after the user ends a session. Never store
the device code, log codes/tokens/forms/URLs with secrets, or send tokens to PC.

The Http interface is a narrow transport boundary. AndroidDeviceFlowHttp in
src/android/java supplies an Android-local form-POST adapter, with default
platform TLS and hostname verification, fixed endpoint and exact field
allowlists, redirect rejection, 10-second connect/read timeouts and a 64 KiB
response limit. It decodes strict UTF-8 JSON into only the known fields, handles
OAuth 4xx errors and sanitizes transport/protocol failures. Malformed responses
terminate the flow, transient I/O errors back off. Neither forms nor response
bodies are logged. Close this adapter on session cancel/disconnect, together
with DeviceFlow.cancel. The Android adapter constructor also requires verified
registration. It has not been enabled or tested with live Microsoft endpoints;
app-registration eligibility is still unverified. The core HTTPS implementation
is tested with fake HTTPS connections and no network. Compile against the
Android SDK jar to check platform API compatibility.

## Proposed future wire extension (not activated)

Protocol v1 must continue rejecting 0x30 through 0x3f. After review, an extension
could define 0x30 AUTH_CHALLENGE, Android -> PC only, as one bounded record:
u16 BE code length (1..32), ASCII alphanumeric/hyphen code bytes, u16 BE URI
length (1..128), exact allowlisted ASCII HTTPS URI bytes, u32 BE expiry seconds
(1..2147483647, matching Android integer range). Require active, locally authorized session, exact payload size,
no trailing bytes. The PC repeats the exact URI allowlist; no userinfo, port,
query, fragment, alternate hosts or arbitrary redirects. Do not send device
code, state, access/refresh token, account profile, credentials, or arbitrary
JSON. Device code is never the human user code. On disconnect or expiration
clear the challenge. If separately approved, 0x31 AUTH_CANCEL is an empty
PC -> Android advisory stop, never a start request or a method of enabling auth.
Any future status display must distinguish Microsoft-token receipt from a
verified Minecraft account. No changes to protocol/ are made by this module. Proposed Java payload codec
AuthChallengeCodec and corresponding C++ parser in pc/auth_challenge.hpp
implement strict bounds and the same exact allowlist; they are not wired
to protocol v1 and cannot dispatch or launch a browser. A future PC UI must
open the system browser only on an explicit user action using a safe OS API,
not a shell command, and discard the code at expiry/disconnect.

## Exact Amethyst integration review

Inspected upstream b0c24f8b7646aeda6dba23bdbb1c71d778ef904f:
- SelectAuthFragment opens MicrosoftLoginFragment (WebView).
- MicrosoftLoginFragment loads login.live.com/oauth20_authorize.srf, a 16-hex
  legacy Xbox-associated client ID, legacy Xbox MBI_SSL scope and
  oauth20_desktop.srf redirect. It watches the ms-xal callback scheme and posts
  the returned URI into ExtraCore.MICROSOFT_LOGIN_TODO.
- mcAccountSpinner's ExtraListener extracts the code and calls
  MicrosoftBackgroundLogin(false, code). A later refresh path calls the same
  class with true and msaRefreshToken.
- MicrosoftBackgroundLogin.performLogin currently obtains its access/refresh
  tokens from legacy login.live.com/oauth20_token.srf; acquireXBLToken submits
  RpsTicket to user.auth.xboxlive.com; acquireXsts requests RETAIL Xbox token
  for rp://api.minecraftservices.com/; acquireMinecraftToken calls
  authentication/login_with_xbox. Then checkMcProfile and fetchOwnedItems
  enforce existing behavior before creating and saving MinecraftAccount.
  Current code treats an existing profile as ownership and only calls
  entitlements when the profile is absent; it distinguishes owned-but-no-name
  from demo. Do not change those checks, fabricate a profile, or mark OAuth
  alone as success.
- Current source logs authorization/refresh code, token request form, access
  token, XBL token, XSTS request/token/UHS, Minecraft token and profile JSON.
  amethyst-redact-auth.patch removes these and sanitizes error propagation
  while retaining safe localized Xbox error mappings. It is a patch only,
  checked against the exact source, not applied upstream.

When verified registration and exact XBL token representation are established:
replace remote-build Microsoft login navigation with a native Android consent
and device-flow coordinator; do not invoke the WebView. Wire the spinner's
existing UI listeners directly to a new Android-local preacquired-token
entrypoint of MicrosoftBackgroundLogin, extracting a shared downstream
XBL/XSTS/Minecraft/profile/entitlement path without weakening checks. Do not
place sensitive token material in ExtraCore, bundles, logs, or the wire. Match
the approved Xbox RpsTicket representation to the actual provider, not by
guessing from the legacy code. Add explicit provider identity to persisted
account metadata and refresh via that same provider, not legacy token endpoint
with the modern token. Preserve existing accounts and legacy refresh behavior
until separately migrated. Only report account success after original
ownership/profile handling and local save succeed. Test all failure and refresh
cases before enabling the feature.

## External PC browser alternative

If device authorization is not supported by the approved registration,
authorization-code flow with PKCE (S256) in the PC's native browser can be
considered only with a permitted registered redirect URI and public client
configuration. For example an authorized loopback redirect could return a
short-lived code to a PC callback listener, with Android retaining the verifier
and validating fresh one-time state before redemption on Android. This would
require a new reviewed protocol permitting a short-lived authorization code
(not device code or tokens), exact redirect binding, session/attempt binding,
strict origin/loopback, verified client registration and replay protection.
This alternative is not implemented or authorized by the current wire spec;
never scrape browser credentials, intercept arbitrary callbacks or send tokens
between devices. No WebView fallback.

References:
- Microsoft device authorization documentation:
  https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-device-code
- Microsoft authorization-code flow / PKCE:
  https://learn.microsoft.com/en-us/entra/identity-platform/v2-oauth2-auth-code-flow
- Device grant standard: https://www.rfc-editor.org/rfc/rfc8628.html

## Verification

Run `./auth/test.sh` from repo root (JDK with --release 8, C++17 compiler). It verifies
local-opt-in and registration gates, fixed endpoint/form shape, exact poll
timing, pending/slow-down, denial/expiry, transport backoff, cancellation even
while a request is in flight, invalid verification URLs and malformed results.
No network or Android hardware is required. Tests never print credentials.
HttpsDeviceFlowHttpTest checks URL and form allowlists, form encoding, redirect
rejection, default connection settings, bounded reads, invalid UTF-8, OAuth
error body handling and sanitized/disconnected failure paths. Java and C++
challenge payload tests validate the same fixture and reject truncation,
trailing data, malformed code, unsafe URI variants, and invalid expiry.
Android adapter compile check (from repo root):
`javac --release 8 -cp android-sdk/platforms/android-37.0/android.jar -d <temporary-dir> auth/src/main/java/mobilegpu/auth/*.java auth/src/android/java/mobilegpu/auth/*.java`.

Check redaction patch without touching upstream:
`git -C Amethyst-Android apply --check "$PWD/auth/amethyst-redact-auth.patch"`.
