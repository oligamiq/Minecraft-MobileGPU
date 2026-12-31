package org.minecraftmobilegpu.android;
import java.io.*;
import org.minecraftmobilegpu.protocol.Wire;
public final class TransferTest {
  public static void main(String[] args)throws Exception{
    byte[] hello=Wire.encode(Wire.HELLO,0,new byte[8]);
    InputStream in=new InputStream(){
      boolean done;
      public int read(){throw new AssertionError("single byte read");}
      public int read(byte[] b,int o,int n){
        if(o!=0||n!=16384)throw new AssertionError("must read full transfer");
        if(done)return -1;
        done=true;System.arraycopy(hello,0,b,0,hello.length);return hello.length;
      }
    };
    Transfer t=new Transfer(in,new OutputStream(){
      public void write(int i){throw new AssertionError("single byte write");}
      public void write(byte[] b,int o,int n){if(o!=0||n!=hello.length)throw new AssertionError("one record");}
    });
    if(Wire.decode(t.read()).type!=Wire.HELLO||t.read()!=null)throw new AssertionError();
    t.write(hello);
    try{t.write(new byte[16385]);throw new AssertionError();}catch(IllegalArgumentException expected){}
    System.out.println("TransferTest PASS");
  }
}
