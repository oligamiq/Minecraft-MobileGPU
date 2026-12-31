package org.minecraftmobilegpu.android;

import android.content.Context;
import android.view.Surface;
import org.minecraftmobilegpu.video.SurfaceEncoder;
import java.io.IOException;

/** Owned by the :game foreground service, not a phone Activity or its views. */
public final class RemoteGameOwner {
    public static final int WIDTH=1280,HEIGHT=720,FPS=60,BITRATE=8000000;
    private final RemoteOwnership ownership=new RemoteOwnership();
    private final SurfaceEncoder encoder;
    private final AccessoryController accessory;
    public RemoteGameOwner(Context service,RemoteSession.Sink sink,AccessoryController.Readiness glfwReady,
                           AccessoryController.Readiness sdlReady,AccessoryController.Status gameFocus)throws IOException {
        if(android.os.Build.VERSION.SDK_INT<26)throw new IOException("Remote PC mode requires Android 8.0 or later");
        encoder=new SurfaceEncoder(SurfaceEncoder.AVC,WIDTH,HEIGHT,FPS,BITRATE);
        try{
            accessory=new AccessoryController(service,sink,
                ()->ownership.inputReady(glfwReady.ready(),sdlReady.ready(),encoder.hasProducedFrame()),
                active->{ownership.usbActive(active);gameFocus.activeChanged(ownership.gameFocused());});
        }catch(RuntimeException e){
            try{encoder.close();}catch(IOException cleanup){e.addSuppressed(cleanup);}
            throw e;
        }
    }
    public SurfaceEncoder encoder(){return encoder;}
    public AccessoryController accessory(){return accessory;}
    /** Must precede the first setupBridgeWindow or SDL acquisition. One-way ownership. */
    public Surface attachProducer(){
        ownership.attachProducer();
        return encoder.inputSurface();
    }
    public boolean producerAttached(){return ownership.producerAttached();}
    public boolean focused(){return ownership.gameFocused();}
    /**
     * Release input/transport immediately. If producer attached, caller must terminate
     * the dedicated :game process (or use a proven native teardown barrier); NEVER
     * close the encoder while a renderer may still hold ANativeWindow/VkSurface/EGLSurface.
     */
    public void requestTermination()throws IOException{
        ownership.requestTermination();
        accessory.close();
        if(ownership.mayReleaseEncoder())encoder.close();
    }
}
