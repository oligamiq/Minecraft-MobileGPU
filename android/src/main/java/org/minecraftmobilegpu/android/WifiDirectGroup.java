package org.minecraftmobilegpu.android;

import android.Manifest;
import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.net.wifi.p2p.WifiP2pGroup;
import android.net.wifi.p2p.WifiP2pManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.util.Collections;

/** Manages an Android Wi-Fi Direct Group Owner (192.168.49.1) for PC TCP clients. */
public final class WifiDirectGroup implements AutoCloseable {
    public interface Listener {
        void onReady(String ssid, String passphrase, String hostIp);
        void onError(String message);
    }

    public static final int PERMISSION_REQUEST_CODE = 40613;
    private final Context context;
    private final Handler main = new Handler(Looper.getMainLooper());
    private WifiP2pManager manager;
    private WifiP2pManager.Channel channel;
    private boolean closed;

    public WifiDirectGroup(Context context) {
        this.context = context.getApplicationContext();
    }

    public static boolean hasPermission(Context ctx) {
        if (Build.VERSION.SDK_INT >= 33) {
            return ctx.checkSelfPermission(Manifest.permission.NEARBY_WIFI_DEVICES) == PackageManager.PERMISSION_GRANTED;
        }
        if (Build.VERSION.SDK_INT >= 23) {
            return ctx.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED;
        }
        return true;
    }

    public static void requestPermission(Activity activity) {
        if (Build.VERSION.SDK_INT >= 33) {
            activity.requestPermissions(new String[]{Manifest.permission.NEARBY_WIFI_DEVICES}, PERMISSION_REQUEST_CODE);
        } else if (Build.VERSION.SDK_INT >= 23) {
            activity.requestPermissions(new String[]{Manifest.permission.ACCESS_FINE_LOCATION}, PERMISSION_REQUEST_CODE);
        }
    }

    @SuppressLint("MissingPermission")
    public void start(Activity activity, Listener listener) {
        if (closed) return;
        if (!hasPermission(context)) {
            if (activity != null) requestPermission(activity);
            listener.onError("Allow Nearby Devices / Location permission, then press again");
            return;
        }
        manager = (WifiP2pManager) context.getSystemService(Context.WIFI_P2P_SERVICE);
        if (manager == null) {
            listener.onError("Wi-Fi Direct unavailable on this device");
            return;
        }
        channel = manager.initialize(context, Looper.getMainLooper(), null);
        if (channel == null) {
            listener.onError("Failed to initialize Wi-Fi Direct channel");
            return;
        }
        main.postDelayed(() -> createGroupWithRetry(listener, 4), 250);
    }

    @SuppressLint("MissingPermission")
    private void createGroupWithRetry(Listener listener, int retriesLeft) {
        if (closed || manager == null || channel == null) return;
        manager.createGroup(channel, new WifiP2pManager.ActionListener() {
            @Override public void onSuccess() {
                pollGroupInfo(listener, 0);
            }
            @Override public void onFailure(int reason) {
                if (closed) return;
                if (retriesLeft > 0 && reason == WifiP2pManager.BUSY) {
                    manager.requestGroupInfo(channel, group -> {
                        if (closed) return;
                        if (group != null && group.getNetworkName() != null && !group.getNetworkName().isEmpty()
                                && group.getPassphrase() != null && !group.getPassphrase().isEmpty()) {
                            listener.onReady(group.getNetworkName(), group.getPassphrase(), "192.168.49.1");
                            return;
                        }
                        if (retriesLeft == 4) {
                            manager.removeGroup(channel, new WifiP2pManager.ActionListener() {
                                @Override public void onSuccess() { main.postDelayed(() -> createGroupWithRetry(listener, retriesLeft - 1), 800); }
                                @Override public void onFailure(int r) { main.postDelayed(() -> createGroupWithRetry(listener, retriesLeft - 1), 800); }
                            });
                        } else {
                            main.postDelayed(() -> createGroupWithRetry(listener, retriesLeft - 1), 800);
                        }
                    });
                } else {
                    listener.onError("Wi-Fi Direct createGroup failed (code " + reason + ")");
                }
            }
        });
    }

    @SuppressLint("MissingPermission")
    private void pollGroupInfo(Listener listener, int attempt) {
        if (closed || manager == null || channel == null) return;
        manager.requestGroupInfo(channel, (WifiP2pGroup group) -> {
            if (closed) return;
            if (group != null && group.getNetworkName() != null && !group.getNetworkName().isEmpty()
                    && group.getPassphrase() != null && !group.getPassphrase().isEmpty()) {
                try { manager.discoverPeers(channel, null); } catch (RuntimeException ignored) {}
                listener.onReady(group.getNetworkName(), group.getPassphrase(), "192.168.49.1");
                return;
            }
            if (attempt < 15) {
                main.postDelayed(() -> pollGroupInfo(listener, attempt + 1), 300);
            } else {
                listener.onError("Timed out reading Wi-Fi Direct SSID/passphrase");
            }
        });
    }

    public static String localLanIpv4() {
        try {
            for (NetworkInterface nif : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!nif.isUp() || nif.isLoopback()) continue;
                String name = nif.getName();
                if (name != null && (name.startsWith("p2p") || name.startsWith("rmnet") || name.startsWith("tun"))) continue;
                for (InetAddress addr : Collections.list(nif.getInetAddresses())) {
                    if (addr instanceof Inet4Address && !addr.isLoopbackAddress() && addr.isSiteLocalAddress()) {
                        return addr.getHostAddress();
                    }
                }
            }
        } catch (Exception ignored) {}
        return null;
    }

    @Override
    public void close() {
        if (closed) return;
        closed = true;
        WifiP2pManager m = manager;
        WifiP2pManager.Channel c = channel;
        manager = null;
        channel = null;
        if (m != null && c != null) {
            try { m.stopPeerDiscovery(c, null); } catch (RuntimeException ignored) {}
            try { m.removeGroup(c, null); } catch (RuntimeException ignored) {}
            if (Build.VERSION.SDK_INT >= 27) {
                try { c.close(); } catch (RuntimeException ignored) {}
            }
        }
    }
}
