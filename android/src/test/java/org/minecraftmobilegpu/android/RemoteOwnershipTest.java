package org.minecraftmobilegpu.android;
public final class RemoteOwnershipTest {
    static void check(boolean v){if(!v)throw new AssertionError();}
    public static void main(String[] args){
        RemoteOwnership o=new RemoteOwnership();
        check(!o.producerAttached() && o.mayReleaseEncoder());
        o.attachProducer();
        check(!o.inputReady(false,true,false));
        check(!o.inputReady(false,false,true));
        check(o.inputReady(false,true,true));
        check(o.inputReady(true,false,false));
        check(o.producerAttached() && !o.mayReleaseEncoder());
        o.usbActive(true); check(o.gameFocused());
        o.phoneUiChanged(); check(o.gameFocused() && !o.mayReleaseEncoder());
        o.usbActive(false); check(!o.gameFocused() && o.producerAttached());
        o.usbActive(true); check(o.gameFocused());
        o.requestTermination(); check(!o.gameFocused() && !o.mayReleaseEncoder());
        try{o.attachProducer();throw new AssertionError();}catch(IllegalStateException expected){}
        o.producerDetached();check(o.mayReleaseEncoder() && !o.gameFocused());
        System.out.println("RemoteOwnershipTest PASS");
    }
}
