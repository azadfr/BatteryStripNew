package cn.wirelesstray.mobile;
import java.net.*;
import java.util.Arrays;
import java.security.GeneralSecurityException;

public class Loopback {
    private static final String KEY="-00010203-04050607-08090A0B-0C0D0E0F";
    static void check(boolean ok) { if (!ok) throw new AssertionError(); }
    static long stableKey(String id) {
        long hash=0xcbf29ce484222325L;
        for (int i=0;i<id.length();i++) { hash^=(id.charAt(i)&0xff); hash*=0x100000001b3L; }
        return hash&0x00ffffffffffffffL;
    }
    public static void main(String[] args) throws Exception {
        check(Protocol.percent(0,100)==0 && Protocol.percent(90,90)==100);
        check(Protocol.percent(-1,100)==-1 && Protocol.percent(1,0)==-1);
        check(Protocol.percent(1,3)==33 && Protocol.percent(2,3)==67);
        for (String invalid:new String[]{"8.8.8.8","127.0.0.1","192.168.1.500","host","::1"}) {
            try {new Protocol(invalid,"1"+KEY);throw new AssertionError();}
            catch (IllegalArgumentException expected) {}
        }
        for (String invalid:new String[]{"0"+KEY,"6"+KEY,"1-123","1"+KEY+"A"}) {
            try {new Protocol("10.0.0.2",invalid);throw new AssertionError();}
            catch (IllegalArgumentException expected) {}
        }
        InetAddress loop=InetAddress.getByName("127.0.0.1");
        try (DatagramSocket socket=new DatagramSocket()) {
            socket.connect(loop,Protocol.PORT);
            socket.setSoTimeout(3000);
            for (int i=1;i<=5;i++) {
                Protocol proto=new Protocol("192.168.1.20",i+KEY);
                byte[] p=Protocol.payload(System.currentTimeMillis(),(i-1)*25,i%2==0);
                byte[] wire=proto.report(p);
                check(!proto.confirmed(wire,p));
                socket.send(new DatagramPacket(wire,wire.length,loop,Protocol.PORT));
                DatagramPacket ack=new DatagramPacket(new byte[44],44);
                socket.receive(ack);
                byte[] reply=Arrays.copyOf(ack.getData(),ack.getLength());
                check(proto.confirmed(reply,p));
                boolean gotControl=false, gotStatus=false;
                long until=System.currentTimeMillis()+2000;
                while (System.currentTimeMillis()<until && (!gotControl || !gotStatus)) {
                    DatagramPacket update=new DatagramPacket(new byte[Protocol.SIZE],Protocol.SIZE);
                    socket.receive(update);
                    byte[] message=Arrays.copyOf(update.getData(),update.getLength());
                    Protocol.Control control=proto.control(message);
                    if (control!=null) {
                        check(control.intervalSeconds==75 && control.forceRefresh);
                        gotControl=true;
                    }
                    Protocol.Status status=proto.status(message);
                    if (status!=null) {
                        check(status.index==0 && status.deviceKey==stableKey("TEST-DEVICE") &&
                              status.level==55 && status.visible && !status.charging);
                        gotStatus=true;
                    }
                }
                check(gotControl && gotStatus);
                p[9]^=1;
                check(!proto.confirmed(reply,p));
                reply[20]^=1;
                try {proto.confirmed(reply,p);throw new AssertionError();}
                catch (GeneralSecurityException expected) {}
            }
        }
        System.out.println("PASS  Android Java <-> C++ UDP: ACK, refresh controls, battery status and stable device keys");
    }
}
