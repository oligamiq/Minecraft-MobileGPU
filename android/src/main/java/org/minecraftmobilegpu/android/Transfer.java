package org.minecraftmobilegpu.android;
import org.minecraftmobilegpu.protocol.Wire;
import java.io.*;
import java.util.Arrays;

/** One full-sized read per AOA transfer; no TCP-style header reads. */
public final class Transfer {
    private final byte[] buffer=new byte[Wire.MAX_RECORD];
    private final InputStream in;
    private final OutputStream out;
    public Transfer(InputStream in,OutputStream out){this.in=in;this.out=out;}
    public byte[] read()throws IOException{
        int n=in.read(buffer,0,buffer.length);
        if(n<0)return null;
        if(n==0)throw new EOFException("empty USB transfer");
        return Arrays.copyOf(buffer,n);
    }
    public void write(byte[] record)throws IOException{
        if(record.length<16||record.length>Wire.MAX_RECORD)throw new IllegalArgumentException("USB record length");
        // A single write on the accessory descriptor. Do not split the header/payload.
        out.write(record,0,record.length);
    }
}
