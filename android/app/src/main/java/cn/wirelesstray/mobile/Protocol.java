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
        final int index, level; final long deviceKey; final boolean charging, visible;
        Status(int index, long deviceKey, int level, boolean charging, boolean visible) {
            this.index=index; this.deviceKey=deviceKey; this.level=level;
            this.charging=charging; this.visible=visible;
        }
    }
    static final class Control {
        final int intervalSeconds; final boolean forceRefresh;
        Control(int intervalSeconds, boolean forceRefresh) {
            this.intervalSeconds=intervalSeconds; this.forceRefresh=forceRefresh;
        }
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
    private byte[] decrypt(byte[] wire, char direction) throws GeneralSecurityException {
        if (wire==null || wire.length!=SIZE || wire[0]!='W' || wire[1]!='T' || wire[2]!='1' ||
            wire[3]!=(byte)direction || wire[4]!=slot) return null;
        return cipher(Cipher.DECRYPT_MODE,wire).doFinal(Arrays.copyOfRange(wire,17,SIZE));
    }
    Status status(byte[] wire) throws GeneralSecurityException {
        byte[] body=decrypt(wire,'S');
        int battery=body==null || body.length!=10?0x100:body[8]&0xff;
        if (body==null || body.length!=10 || (body[0]&0xff)>63 ||
            (battery>100 && battery!=0xff) || (body[9]&0xfc)!=0) return null;
        long deviceKey=0;
        for (int i=1;i<=7;i++) deviceKey=(deviceKey<<8)|(body[i]&0xffL);
        if (deviceKey==0) return null;
        return new Status(body[0]&0xff,deviceKey,battery==0xff?-1:battery,
                          (body[9]&1)!=0,(body[9]&2)==0);
    }
    Control control(byte[] wire) throws GeneralSecurityException {
        byte[] body=decrypt(wire,'C');
        if (body==null || body.length!=10 || body[0]!=1 || (body[1]&0xfe)!=0) return null;
        long seconds=((body[2]&0xffL)<<24)|((body[3]&0xffL)<<16)|((body[4]&0xffL)<<8)|(body[5]&0xffL);
        if (seconds<1 || seconds>86400 || body[6]!=0 || body[7]!=0 || body[8]!=0 || body[9]!=0) return null;
        return new Control((int)seconds,(body[1]&1)!=0);
    }

    boolean confirmed(byte[] wire, byte[] body) throws GeneralSecurityException {
        if (wire.length!=SIZE || wire[0]!='W' || wire[1]!='T' || wire[2]!='1' ||
            wire[3]!='A' || wire[4]!=slot) return false;
        byte[] reply=cipher(Cipher.DECRYPT_MODE,wire).doFinal(Arrays.copyOfRange(wire,17,SIZE));
        return MessageDigest.isEqual(body,reply);
    }
}
