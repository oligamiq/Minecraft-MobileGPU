package org.minecraftmobilegpu.android;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.*;
import android.hardware.usb.*;
import android.os.*;
import android.system.ErrnoException;
import android.system.Os;
import android.widget.Toast;
import org.minecraftmobilegpu.protocol.Wire;
import java.io.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * Explicitly started accessory session (Activity or game-service owned). No OS input injection.
 * Except sendVideo(), public methods and all game input dispatch run on main.
 */
public final class AccessoryController implements AutoCloseable {
    public interface Readiness { boolean ready(); }
    public interface Status { void activeChanged(boolean active); }
    private static final String MANUFACTURER="MobileGPU", MODEL="Minecraft Remote", VERSION="1";
    private final Context context;
    // In ordinary foreground mode, phone UI owns input. In service mode no
    // Activity is retained and phone focus is checked only at explicit start.
    private final Activity foregroundActivity;
    private final Status status;
    private final UsbManager manager;
    private final Handler main=new Handler(Looper.getMainLooper());
    private final String permissionAction;
    private final RemoteSession.Sink sink;
    private final Readiness readiness;
    private volatile Link link;
    private long nextGeneration;
    private boolean disposed;
    private final BroadcastReceiver receiver=new BroadcastReceiver(){
        @SuppressWarnings("deprecation")
        @Override public void onReceive(Context c,Intent i){
            if(UsbManager.ACTION_USB_ACCESSORY_DETACHED.equals(i.getAction())){
                Link l=link;
                UsbAccessory a=i.getParcelableExtra(UsbManager.EXTRA_ACCESSORY);
                if(l!=null&&(a==null||l.accessory.equals(a)))stop();
            }else if(permissionAction.equals(i.getAction())){
                // A grant never starts a session. User must press Start again locally.
                toast("USB permission response received. Select Remote PC again to start.");
            }
        }
    };
    public AccessoryController(Activity activity,RemoteSession.Sink sink,Readiness readiness){
        this(activity,activity,sink,readiness,active->{});
    }
    /** Game-service owner: no Activity held; local start still requires a visible Activity. */
    public AccessoryController(Context context,RemoteSession.Sink sink,Readiness readiness,Status status){
        this(context,null,sink,readiness,status);
    }
    private AccessoryController(Context context,Activity foregroundActivity,RemoteSession.Sink sink,Readiness readiness,Status status){
        assertMain();
        this.context=context.getApplicationContext();
        this.foregroundActivity=foregroundActivity;this.sink=sink;this.readiness=readiness;this.status=status;
        manager=(UsbManager)this.context.getSystemService(Context.USB_SERVICE);
        permissionAction=this.context.getPackageName()+".MOBILEGPU_USB_PERMISSION";
        IntentFilter f=new IntentFilter(UsbManager.ACTION_USB_ACCESSORY_DETACHED);
        f.addAction(permissionAction);
        if(Build.VERSION.SDK_INT>=33)this.context.registerReceiver(receiver,f,Context.RECEIVER_NOT_EXPORTED);
        else this.context.registerReceiver(receiver,f);
    }
    private static void assertMain(){if(Looper.myLooper()!=Looper.getMainLooper())throw new IllegalStateException("main thread required");}
    private void toast(String s){Toast.makeText(context,s,Toast.LENGTH_SHORT).show();}
    private static boolean matches(UsbAccessory a){
        return MANUFACTURER.equals(a.getManufacturer())&&MODEL.equals(a.getModel())&&VERSION.equals(a.getVersion());
    }
    /** Invoke from the on-phone menu only. Permission is never inferred from HELLO. */
    public void toggle(){
        if(foregroundActivity==null)throw new IllegalStateException("local Activity required");
        toggle(foregroundActivity);
    }
    public void toggle(Activity activity){
        assertMain();
        if(disposed)return;
        if(link!=null){stop();toast("Remote PC stopped");return;}
        if(manager==null){toast("USB accessory mode unavailable");return;}
        if(!activity.hasWindowFocus()||!readiness.ready()){toast("Game input is not ready");return;}
        UsbAccessory selected=null;
        UsbAccessory[] list=manager.getAccessoryList();
        if(list!=null)for(UsbAccessory a:list)if(matches(a)){
            if(selected!=null){toast("Multiple matching USB accessories; disconnect extras");return;}
            selected=a;
        }
        if(selected==null){toast("Connect the selected MobileGPU PC accessory first");return;}
        if(!manager.hasPermission(selected)){
            Intent i=new Intent(permissionAction).setPackage(activity.getPackageName());
            PendingIntent pi=PendingIntent.getBroadcast(activity,0,i,PendingIntent.FLAG_IMMUTABLE|PendingIntent.FLAG_UPDATE_CURRENT);
            try{manager.requestPermission(selected,pi);}catch(RuntimeException e){toast("Unable to request USB permission");}
            return;
        }
        try{
            ParcelFileDescriptor pfd=manager.openAccessory(selected);
            if(pfd==null){toast("Cannot open USB accessory");return;}
            Link l;
            try{l=new Link(selected,pfd);}catch(RuntimeException e){
                try{pfd.close();}catch(IOException ignored){}
                throw e;
            }
            link=l;l.start();toast("Waiting for Remote PC handshake");
        }catch(RuntimeException e){stop();toast("Cannot open USB accessory");}
    }
    /** On local pause/focus/surface loss: release before native game teardown. */
    public void stop(){
        assertMain();Link l=link;
        if(l!=null){link=null;l.shutdown();l.release();l.notifyInactive();}
    }
    public void captureChanged(){
        assertMain();Link l=link;
        if(l!=null&&!l.dead.get()){
            try{l.session.captureChanged();}catch(RuntimeException e){l.fail();}
        }
    }
    public boolean active(){return sessionGeneration()!=0;}
    /** Nonzero only for a fully established session; generations never reused. */
    public long sessionGeneration(){
        Link l=link;return l!=null&&!l.dead.get()&&l.active?l.generation:0;
    }
    /** Nonblocking encoder-thread enqueue. Queue overflow closes the entire session. */
    public boolean sendVideo(int type,byte[] payload){
        return sendVideo(sessionGeneration(),type,payload);
    }
    /** Prevent stale encoder work from crossing into a newly connected session. */
    public boolean sendVideo(long generation,int type,byte[] payload){
        if(type!=Wire.VIDEO_CONFIG&&type!=Wire.VIDEO_CHUNK)throw new IllegalArgumentException("not video");
        Link l=link;
        if(generation==0||l==null||l.generation!=generation||!l.active||l.dead.get())return false;
        try{l.enqueue(type,payload);return true;}catch(RuntimeException e){l.fail();return false;}
    }
    @Override public void close(){
        assertMain();if(disposed)return;disposed=true;stop();context.unregisterReceiver(receiver);
    }
    private final class Link {
        final UsbAccessory accessory;
        final long generation=++nextGeneration;
        boolean statusActive;
        final ParcelFileDescriptor pfd;
        final Transfer transfer;
        final AtomicBoolean dead=new AtomicBoolean();
        final ArrayBlockingQueue<Wire.Record> queue=new ArrayBlockingQueue<>(128);
        final Wire.Sequence outgoing=new Wire.Sequence();
        final RemoteSession session;
        final Thread reader,writer;
        volatile boolean active;
        Link(UsbAccessory accessory,ParcelFileDescriptor pfd){
            this.accessory=accessory;this.pfd=pfd;
            // A FileOutputStream may retry short native writes. Use exactly one
            // Os.write and close on a short result rather than splitting a record.
            transfer=new Transfer(new FileInputStream(pfd.getFileDescriptor()),new OutputStream(){
                @Override public void write(int b) throws IOException {throw new IOException("record write required");}
                @Override public void write(byte[] b,int off,int len) throws IOException {
                    try{
                        if(Os.write(pfd.getFileDescriptor(),b,off,len)!=len)
                            throw new IOException("short USB write");
                    }catch(ErrnoException e){throw new IOException("USB write failed",e);}
                }
            });
            session=new RemoteSession(sink,this::enqueue);
            reader=new Thread(this::readLoop,"MobileGPU AOA read");
            writer=new Thread(this::writeLoop,"MobileGPU AOA write");
        }
        void start(){
            writer.start();reader.start();
            main.postDelayed(()->{if(link==this&&!active)fail();},10000);
        }
        void enqueue(int t,byte[] p){
            if(dead.get())throw new IllegalStateException("closed");
            Wire.validate(t,p);
            if(!queue.offer(new Wire.Record(t,0,p)))throw new IllegalStateException("USB writer backpressure");
        }
        void writeLoop(){
            try{
                while(!dead.get()){
                    Wire.Record r=queue.take();
                    if(dead.get())break;
                    transfer.write(Wire.encode(r.type,outgoing.next(),r.payload));
                }
            }catch(IOException|InterruptedException|RuntimeException e){fail();}
        }
        void readLoop(){
            try{
                while(!dead.get()){
                    byte[] record=transfer.read();
                    if(record==null)break;
                    CountDownLatch dispatched=new CountDownLatch(1);
                    if(!main.post(()->{
                        try{
                            if(link!=this||dead.get())return;
                            if((foregroundActivity!=null&&!foregroundActivity.hasWindowFocus())||!readiness.ready()){fail();return;}
                            session.receive(record,record.length);
                            active=session.active();
                            if(active&&!statusActive){statusActive=true;status.activeChanged(true);}
                        }catch(RuntimeException e){fail();}
                        finally{dispatched.countDown();}
                    }))throw new IOException("main thread stopped");
                    if(!dispatched.await(5,TimeUnit.SECONDS))throw new IOException("input dispatch stalled");
                }
            }catch(IOException|InterruptedException|RuntimeException e){/* session failure */}
            finally{fail();}
        }
        void shutdown(){
            if(!dead.compareAndSet(false,true))return;
            active=false;queue.clear();
            try{pfd.close();}catch(IOException ignored){}
            reader.interrupt();writer.interrupt();
        }
        void release(){try{session.close();}catch(RuntimeException ignored){/* release attempted for every tracked item */}}
        void notifyInactive(){if(statusActive){statusActive=false;status.activeChanged(false);}}
        void fail(){
            shutdown();
            // Never release a newly started session from a stale USB worker.
            Runnable cleanup=()->{if(link==this){link=null;release();notifyInactive();toast("Remote PC disconnected");}};
            if(Looper.myLooper()==Looper.getMainLooper())cleanup.run();else main.postAtFrontOfQueue(cleanup);
        }
    }
}
