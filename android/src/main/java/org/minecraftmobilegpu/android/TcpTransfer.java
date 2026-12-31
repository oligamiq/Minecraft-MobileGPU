package org.minecraftmobilegpu.android;

import org.minecraftmobilegpu.protocol.Wire;
import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;

/** Exact MCPG v1 record framing over a TCP stream. */
public final class TcpTransfer {
    private final DataInputStream in;
    private final OutputStream out;

    public TcpTransfer(InputStream in, OutputStream out) {
        this.in = new DataInputStream(in);
        this.out = out;
    }

    public byte[] read() throws IOException {
        byte[] header = new byte[Wire.HEADER_SIZE];
        try {
            in.readFully(header, 0, Wire.HEADER_SIZE);
        } catch (EOFException e) {
            return null;
        }
        if (header[0] != 'M' || header[1] != 'C' || header[2] != 'P' || header[3] != 'G'
                || header[4] != 1 || header[6] != 0 || header[7] != 0) {
            throw new IOException("Invalid MCPG header");
        }
        int len = ((header[8] & 0xFF) << 24)
                | ((header[9] & 0xFF) << 16)
                | ((header[10] & 0xFF) << 8)
                | (header[11] & 0xFF);
        if (len < 0 || len > Wire.MAX_PAYLOAD) {
            throw new IOException("MCPG payload length out of range: " + len);
        }
        byte[] record = Arrays.copyOf(header, Wire.HEADER_SIZE + len);
        if (len > 0) {
            in.readFully(record, Wire.HEADER_SIZE, len);
        }
        return record;
    }

    public void write(byte[] record) throws IOException {
        if (record.length < Wire.HEADER_SIZE || record.length > Wire.MAX_RECORD) {
            throw new IllegalArgumentException("MCPG record length");
        }
        out.write(record, 0, record.length);
        out.flush();
    }
}
