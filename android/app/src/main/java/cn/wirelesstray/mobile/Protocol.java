package cn.wirelesstray.mobile;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.UnknownHostException;
import java.nio.ByteBuffer;
import java.security.GeneralSecurityException;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

final class Protocol {
    static final int PORT = 47821, SIZE = 43;
    static final class Status {
        final long index; final int level, seconds, refresh; final boolean charging; String name;
        Status(long index,int level,boolean charging,int seconds,int refresh) {this.index=index;this.level=level;this.charging=charging;this.seconds=seconds;this.refresh=refresh;}
    }
    static final String[] NAMES = {"红米 K80 Pro", "小新 Pad Pro 2022", "魅族 20 classic",
                                   "MEIZU 18 Pro", "小新 Pad 2024"};
    private static final SecureRandom RANDOM = new SecureRandom();
    final InetAddress host;
    final byte slot;
    private final SecretKeySpec key;

    Protocol(String address, String code) {
        String[] parts = address.trim().split("\\.", -1);
        if (parts.length != 4) throw invalidAddress();
        byte[] ip = new byte[4];
        for (int i=0; i<4; i++) {
            if (!parts[i].matches("[0-9]{1,3}") || Integer.parseInt(parts[i]) > 255) throw invalidAddress();
            ip[i] = (byte)Integer.parseInt(parts[i]);
        }
        try { host = InetAddress.getByAddress(ip); }
        catch (UnknownHostException e) { throw invalidAddress(); }
        if (!host.isSiteLocalAddress()) throw invalidAddress();
        String clean = code.replace("-", "").replace(" ", "").trim();
        if (!clean.matches("[1-5][0-9a-fA-F]{32}"))
            throw new IllegalArgumentException("配对码应包含首位机型编号和 32 位十六进制字符");
        slot = (byte)(clean.charAt(0)-'0');
        byte[] secret = new byte[16];
        for (int i=0; i<16; i++) secret[i]=(byte)Integer.parseInt(clean.substring(1+2*i,3+2*i),16);
        key = new SecretKeySpec(secret,"AES");
    }

    private static IllegalArgumentException invalidAddress() {
        return new IllegalArgumentException("请输入电脑端显示的局域网 IPv4 地址");
    }
    static int percent(int level, int scale) {
        if (level < 0 || scale <= 0 || level > scale) return -1;
        return (int)((level*100L + scale/2)/scale);
    }
    static byte[] payload(long time, int level, boolean charging) {
        if (level<0 || level>100) throw new IllegalArgumentException("无效电量");
        return ByteBuffer.allocate(10).putLong(time).put((byte)level).put((byte)(charging?1:0)).array();
    }
    private Cipher cipher(int mode, byte[] wire) throws GeneralSecurityException {
        Cipher c = Cipher.getInstance("AES/GCM/NoPadding");
        c.init(mode,key,new GCMParameterSpec(128,wire,5,12));
        c.updateAAD(wire,0,5);
        return c;
    }
    byte[] report(byte[] body) throws GeneralSecurityException {
        byte[] wire = new byte[SIZE];
        RANDOM.nextBytes(wire);
        wire[0]='W'; wire[1]='T'; wire[2]='1'; wire[3]='R'; wire[4]=slot;
        byte[] data = cipher(Cipher.ENCRYPT_MODE,wire).doFinal(body);
        System.arraycopy(data,0,wire,17,data.length);
        return wire;
    }
    boolean exchange(DatagramSocket socket,byte[] body) throws IOException, GeneralSecurityException {
        socket.connect(host,PORT);
        socket.setSoTimeout(3000);
        byte[] wire=report(body);
        socket.send(new DatagramPacket(wire,wire.length,host,PORT));
        byte[] answer=new byte[SIZE+1];
        DatagramPacket packet=new DatagramPacket(answer,answer.length);
        socket.receive(packet);
        return confirmed(Arrays.copyOf(answer,packet.getLength()),body);
    }
    Status status(byte[] wire) throws GeneralSecurityException {
        if (wire.length>=41 && wire.length<=553 && wire[0]=='W' && wire[1]=='T' && wire[2]=='1' && wire[3]=='N' && wire[4]==slot) {
            byte[] body=cipher(Cipher.DECRYPT_MODE,wire).doFinal(Arrays.copyOfRange(wire,17,wire.length));
            Status result=new Status(ByteBuffer.wrap(body).getLong(),-1,false,0,0);
            result.name=new String(body,8,body.length-8,java.nio.charset.StandardCharsets.UTF_8); return result;
        }
        if (wire.length != SIZE || wire[0]!='W' || wire[1]!='T' || wire[2]!='1' ||
            (wire[3]!='D' && wire[3]!='C') || wire[4]!=slot) return null;
        byte[] body = cipher(Cipher.DECRYPT_MODE,wire).doFinal(Arrays.copyOfRange(wire,17,SIZE));
        if(body.length!=10) return null;
        ByteBuffer b=ByteBuffer.wrap(body);
        if(wire[3]=='C') return new Status(0,-1,false,b.getInt(),b.getInt());
        long id=b.getLong(); int level=b.get()&255;
        return new Status(id,level<=100?level:-1,(b.get()&1)!=0,0,0);
    }
    Status receiveStatus(DatagramSocket socket) throws IOException, GeneralSecurityException {
        socket.setSoTimeout(1000);
        byte[] answer=new byte[554];
        DatagramPacket packet=new DatagramPacket(answer,answer.length);
        socket.receive(packet);
        return status(Arrays.copyOf(answer,packet.getLength()));
    }

    boolean confirmed(byte[] wire, byte[] body) throws GeneralSecurityException {
        if (wire.length!=SIZE || wire[0]!='W' || wire[1]!='T' || wire[2]!='1' ||
            wire[3]!='A' || wire[4]!=slot) return false;
        byte[] reply=cipher(Cipher.DECRYPT_MODE,wire).doFinal(Arrays.copyOfRange(wire,17,SIZE));
        return MessageDigest.isEqual(body,reply);
    }
}
