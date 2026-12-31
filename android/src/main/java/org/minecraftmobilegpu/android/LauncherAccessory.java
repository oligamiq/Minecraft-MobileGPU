package org.minecraftmobilegpu.android;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbAccessory;
import android.hardware.usb.UsbManager;
import android.os.ParcelFileDescriptor;
import android.system.ErrnoException;
import android.system.Os;
import org.minecraftmobilegpu.android.auth.LauncherSession;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.util.concurrent.ArrayBlockingQueue;

/** USB owner of one launcher sign-in session. Started only by a local button press. */
public final class LauncherAccessory implements AutoCloseable {
    private final LauncherSession.Account account;
    private Link link;

    public LauncherAccessory(LauncherSession.Account account) { this.account = account; }

    /** @return a short status for the phone screen. */
    public String connect(Activity activity) {
        close();
        UsbManager manager = (UsbManager) activity.getSystemService(Context.USB_SERVICE);
        if (manager == null) return "USB accessory mode unavailable";
        UsbAccessory selected = null;
        UsbAccessory[] list = manager.getAccessoryList();
        if (list != null) for (UsbAccessory a : list) {
            if ("MobileGPU".equals(a.getManufacturer()) && "Minecraft Remote".equals(a.getModel())
                    && "1".equals(a.getVersion())) {
                if (selected != null) return "Disconnect extra accessories";
                selected = a;
            }
        }
        if (selected == null) return "Start mobilegpu-viewer --login on the PC, then press again";
        if (!manager.hasPermission(selected)) {
            Intent i = new Intent(activity.getPackageName() + ".MOBILEGPU_USB_PERMISSION")
                    .setPackage(activity.getPackageName());
            manager.requestPermission(selected, PendingIntent.getBroadcast(activity, 0, i,
                    PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
            return "Allow USB access, then press again";
        }
        ParcelFileDescriptor pfd = manager.openAccessory(selected);
        if (pfd == null) return "Cannot open USB accessory";
        link = new Link(pfd);
        return "Connected. Continue on the PC.";
    }
    @Override public void close() {
        if (link != null) link.shutdown();
        link = null;
    }
    private final class Link {
        private final ParcelFileDescriptor pfd;
        private final Transfer transfer;
        private final ArrayBlockingQueue<byte[]> queue = new ArrayBlockingQueue<>(32);
        private final LauncherSession session;
        private final Thread reader, writer;
        private volatile boolean dead;

        Link(ParcelFileDescriptor descriptor) {
            pfd = descriptor;
            transfer = new Transfer(new FileInputStream(pfd.getFileDescriptor()), new OutputStream() {
                @Override public void write(int b) throws IOException { throw new IOException("record write required"); }
                @Override public void write(byte[] b, int off, int len) throws IOException {
                    try {
                        if (Os.write(pfd.getFileDescriptor(), b, off, len) != len) throw new IOException("short USB write");
                    } catch (ErrnoException e) { throw new IOException("USB write failed", e); }
                }
            });
            session = new LauncherSession(record -> {
                if (dead || !queue.offer(record)) throw new IllegalStateException("USB writer unavailable");
            }, account);
            writer = new Thread(() -> {
                try { while (!dead) transfer.write(queue.take()); }
                catch (IOException | InterruptedException | RuntimeException e) { shutdown(); }
            }, "MobileGPU sign-in write");
            reader = new Thread(() -> {
                try {
                    byte[] record;
                    while (!dead && (record = transfer.read()) != null) session.receive(record, record.length);
                } catch (IOException | RuntimeException e) { /* session over */ }
                finally { shutdown(); }
            }, "MobileGPU sign-in read");
            writer.start();
            reader.start();
        }
        synchronized void shutdown() {
            if (dead) return;
            dead = true;
            session.close();
            queue.clear();
            try { pfd.close(); } catch (IOException ignored) { }
            writer.interrupt();
            reader.interrupt();
        }
    }
}
