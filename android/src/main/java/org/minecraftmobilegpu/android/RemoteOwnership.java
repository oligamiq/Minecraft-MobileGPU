package org.minecraftmobilegpu.android;
/** Main-thread owned; one producer attachment per game process, never UI surface ownership. */
public final class RemoteOwnership {
    private boolean everAttached, attached, usbActive, terminating;
    public void attachProducer(){
        if(everAttached||terminating)throw new IllegalStateException("remote producer cannot be attached twice");
        everAttached=true;attached=true;
    }
    public void producerDetached(){attached=false;usbActive=false;}
    public boolean producerAttached(){return attached;}
    public boolean inputReady(boolean glfwReady,boolean sdlVideoReady,boolean encoderProducedFrame){
        return attached&&!terminating&&(glfwReady||(sdlVideoReady&&encoderProducedFrame));
    }
    public void usbActive(boolean active){usbActive=active&&attached&&!terminating;}
    public boolean gameFocused(){return attached&&usbActive&&!terminating;}
    public void requestTermination(){terminating=true;usbActive=false;}
    public boolean mayReleaseEncoder(){return !attached;}
    /** Ordinary phone UI visibility/focus changes are irrelevant to remote ownership. */
    public void phoneUiChanged(){}
}
