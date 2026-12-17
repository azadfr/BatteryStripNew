package cn.wirelesstray.mobile;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.media.MediaPlayer;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.wifi.WifiManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;
import android.net.Uri;
import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.SocketTimeoutException;
import java.security.GeneralSecurityException;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Date;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

public final class SyncService extends Service {
    private static final String CHANNEL="battery_sync";
    private static final String ALERT_CHANNEL="battery_alerts";
    private static final int ID=102;
    static volatile String status="未启动";
    static volatile boolean running;
    static volatile String devicesText="本机设备：等待读取\n电脑端设备：等待接收";
    static volatile int level=-1;
    static volatile boolean charging;
    static final int[] deviceLevels=new int[64];
    static final boolean[] deviceKnown=new boolean[64];
    static final boolean[] deviceCharging=new boolean[64];
    static final long[] deviceKeys=new long[64];
    static { Arrays.fill(deviceLevels,-1); }

    private final ExecutorService io=Executors.newSingleThreadExecutor();
    private final AtomicBoolean forceRequested=new AtomicBoolean(true);
    private final Map<Long,Integer> lastLevels=new HashMap<>();
    private NotificationManager notifications;
    private Protocol target;
    private volatile int generation;
    private volatile boolean registered;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;
    private volatile DatagramSocket activeSocket;
    private MediaPlayer player;

    private Notification notification(String text) {
        int flags=PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class),flags);
        PendingIntent stop=PendingIntent.getService(this,1,new Intent(this,SyncService.class).setAction("stop"),flags);
        return new Notification.Builder(this,CHANNEL).setSmallIcon(R.drawable.status)
            .setContentTitle("WirelessTray 电量同步").setContentText(text)
            .setContentIntent(open).setOnlyAlertOnce(true).setOngoing(true)
            .addAction(new Notification.Action.Builder(android.graphics.drawable.Icon.createWithResource(
                this,android.R.drawable.ic_menu_close_clear_cancel),"停止",stop).build()).build();
    }

    private void display(String text) {
        status=text;
        if (notifications!=null && notifications.areNotificationsEnabled())
            notifications.notify(ID,notification(text));
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @SuppressWarnings("deprecation")
    @Override public void onCreate() {
        super.onCreate();
        notifications=getSystemService(NotificationManager.class);
        PowerManager power=getSystemService(PowerManager.class);
        wakeLock=power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"WirelessTray:sync");
        WifiManager wifi=getSystemService(WifiManager.class);
        wifiLock=wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF,"WirelessTray:wifi");
        notifications.createNotificationChannel(new NotificationChannel(
            CHANNEL,"电量同步",NotificationManager.IMPORTANCE_LOW));
        notifications.createNotificationChannel(new NotificationChannel(
            ALERT_CHANNEL,"电量阈值告警",NotificationManager.IMPORTANCE_HIGH));
    }

    @Override public int onStartCommand(Intent intent,int flags,int id) {
        if (intent!=null && "stop".equals(intent.getAction())) {
            stopSelf();
            return START_NOT_STICKY;
        }
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        try {
            target=new Protocol(prefs.getString("host",""),prefs.getString("code",""));
        } catch (IllegalArgumentException e) {
            display("配对信息无效，请返回应用检查电脑地址和配对码");
            stopSelf();
            return START_NOT_STICKY;
        }
        status="正在连接电脑…";
        if (Build.VERSION.SDK_INT>=29)
            startForeground(ID,notification(status),ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        else startForeground(ID,notification(status));

        int session=++generation;
        running=true;
        forceRequested.set(true);
        if (wakeLock!=null && !wakeLock.isHeld()) wakeLock.acquire();
        if (wifiLock!=null && !wifiLock.isHeld()) wifiLock.acquire();
        IntentFilter filter=new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
        if (!registered) {
            if (Build.VERSION.SDK_INT>=33) registerReceiver(receiver,filter,Context.RECEIVER_NOT_EXPORTED);
            else registerReceiver(receiver,filter);
            registered=true;
        }
        io.execute(()->communicationLoop(target,session));
        return START_STICKY;
    }

    private boolean readBattery(Intent it) {
        int next=it==null || !it.getBooleanExtra(BatteryManager.EXTRA_PRESENT,true) ? -1 :
            Protocol.percent(it.getIntExtra(BatteryManager.EXTRA_LEVEL,-1),
                             it.getIntExtra(BatteryManager.EXTRA_SCALE,-1));
        int state=it==null?0:it.getIntExtra(BatteryManager.EXTRA_STATUS,0);
        boolean plugged=state==BatteryManager.BATTERY_STATUS_CHARGING || state==BatteryManager.BATTERY_STATUS_FULL;
        boolean changed=level!=next || charging!=plugged;
        level=next;
        charging=plugged;
        return changed;
    }

    private final BroadcastReceiver receiver=new BroadcastReceiver() {
        @Override public void onReceive(Context context,Intent intent) {
            if (readBattery(intent)) forceRequested.set(true);
            publishDevicesText();
        }
    };

    private long intervalMs() {
        int value=getSharedPreferences("settings",MODE_PRIVATE).getInt("interval",120);
        return Math.max(1000L,Math.min(86400000L,value*1000L));
    }

    @SuppressWarnings("deprecation")
    private Network wifi() {
        ConnectivityManager manager=getSystemService(ConnectivityManager.class);
        if (manager==null) return null;
        for (Network network:manager.getAllNetworks()) {
            NetworkCapabilities cap=manager.getNetworkCapabilities(network);
            if (cap!=null && cap.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) &&
                !cap.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return network;
        }
        return null;
    }

    private void communicationLoop(Protocol dest,int session) {
        DatagramSocket socket=null;
        Network boundNetwork=null;
        byte[] awaitingBody=null;
        long awaitingUntil=0;
        long nextSend=0;
        String lastAck="";
        while (running && generation==session && !Thread.currentThread().isInterrupted()) {
            try {
                Network available=wifi();
                if (available==null) {
                    closeSocket(socket);
                    socket=null;
                    activeSocket=null;
                    boundNetwork=null;
                    display("等待 Wi-Fi 连接；同步服务仍在运行");
                    Thread.sleep(1000);
                    continue;
                }
                if (socket==null || !available.equals(boundNetwork) || socket.isClosed()) {
                    closeSocket(socket);
                    socket=new DatagramSocket();
                    available.bindSocket(socket);
                    socket.connect(dest.host,Protocol.PORT);
                    socket.setSoTimeout(350);
                    activeSocket=socket;
                    boundNetwork=available;
                    nextSend=0;
                    awaitingBody=null;
                }

                long now=SystemClock.elapsedRealtime();
                if (forceRequested.getAndSet(false) || now>=nextSend) {
                    readBattery(registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
                    int current=level;
                    boolean power=charging;
                    if (current<0) {
                        display("暂时无法读取系统电量");
                        nextSend=now+5000;
                    } else {
                        byte[] body=Protocol.payload(System.currentTimeMillis(),current,power);
                        byte[] wire=dest.report(body);
                        socket.send(new DatagramPacket(wire,wire.length));
                        awaitingBody=body;
                        awaitingUntil=now+3000;
                        nextSend=now+intervalMs();
                        updateLocal(current,power);
                    }
                }

                byte[] answer=new byte[Protocol.SIZE+1];
                DatagramPacket packet=new DatagramPacket(answer,answer.length);
                try {
                    socket.receive(packet);
                } catch (SocketTimeoutException timeout) {
                    now=SystemClock.elapsedRealtime();
                    if (awaitingBody!=null && now>awaitingUntil) {
                        awaitingBody=null;
                        if (!lastAck.equals("timeout")) {
                            display("电脑暂未确认；检查地址、防火墙和配对状态");
                            lastAck="timeout";
                        }
                    }
                    continue;
                }
                if (packet.getLength()!=Protocol.SIZE) continue;
                byte[] wire=Arrays.copyOf(answer,Protocol.SIZE);
                boolean accepted=false;
                try {
                    if (awaitingBody!=null && dest.confirmed(wire,awaitingBody)) {
                        awaitingBody=null;
                        lastAck="ok";
                        String time=new SimpleDateFormat("HH:mm:ss",Locale.CHINA).format(new Date());
                        display(Protocol.NAMES[dest.slot-1]+"  ·  "+level+"%"+
                            (charging?"  充电中":"")+"  ·  "+time+"  电脑已确认");
                        accepted=true;
                    }
                    if (!accepted) {
                        Protocol.Control control=dest.control(wire);
                        if (control!=null) {
                            SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
                            int old=prefs.getInt("interval",120);
                            if (old!=control.intervalSeconds)
                                prefs.edit().putInt("interval",control.intervalSeconds).apply();
                            if (control.forceRefresh) nextSend=SystemClock.elapsedRealtime();
                            else if (old!=control.intervalSeconds)
                                nextSend=SystemClock.elapsedRealtime()+control.intervalSeconds*1000L;
                            accepted=true;
                        }
                    }
                    if (!accepted) {
                        Protocol.Status update=dest.status(wire);
                        if (update!=null) {
                            updateRemote(update.index,update.deviceKey,update.level,update.charging,update.visible);
                            accepted=true;
                        }
                    }
                } catch (GeneralSecurityException ignored) {
                    // Ignore unauthenticated, malformed or unrelated UDP data.
                }
            } catch (InterruptedException interrupted) {
                Thread.currentThread().interrupt();
                break;
            } catch (IOException | RuntimeException failure) {
                closeSocket(socket);
                socket=null;
                boundNetwork=null;
                activeSocket=null;
                awaitingBody=null;
                display("无法连接电脑；检查 Wi-Fi、局域网权限和电脑端接收设置");
                try { Thread.sleep(1000); }
                catch (InterruptedException interrupted) { Thread.currentThread().interrupt(); break; }
            }
        }
        closeSocket(socket);
        if (activeSocket==socket) activeSocket=null;
    }

    private void closeSocket(DatagramSocket socket) {
        if (socket!=null && !socket.isClosed()) socket.close();
    }

    private void updateLocal(int value,boolean power) {
        level=value;
        charging=power;
        alert(Long.MIN_VALUE,value,-1);
        publishDevicesText();
    }

    private void updateRemote(int index,long deviceKey,int value,boolean power,boolean visible) {
        if (index<0 || index>=deviceLevels.length) return;
        deviceKeys[index]=deviceKey;
        deviceKnown[index]=visible;
        deviceLevels[index]=visible?value:-1;
        deviceCharging[index]=visible && value>=0 && power;
        if (visible && value>=0) alert(deviceKey,value,index);
        else lastLevels.remove(deviceKey);
        publishDevicesText();
    }

    private void alert(long deviceKey,int value,int notificationIndex) {
        if (value<0 || value>100) return;
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        int yellow=prefs.getInt("yellow",30), red=prefs.getInt("red",15);
        int previous=lastLevels.containsKey(deviceKey)?lastLevels.get(deviceKey):101;
        boolean redCross=red>0 && previous>=red && value<red;
        boolean yellowCross=previous>=yellow && value<yellow;
        String suffix=deviceKey==Long.MIN_VALUE?"_local":"_"+Long.toHexString(deviceKey);
        boolean soundEnabled=prefs.getBoolean("sound"+suffix,prefs.getBoolean("sound",false));
        boolean notifyEnabled=prefs.getBoolean("notify"+suffix,prefs.getBoolean("notify",true));
        int threshold=redCross?red:(yellowCross?yellow:0);
        if (threshold>0) {
            if (soundEnabled) playAlertRecording(prefs.getString("recording",""));
            if (notifyEnabled) postAlert(notificationIndex,value,threshold);
        }
        lastLevels.put(deviceKey,value);
    }

    private void playAlertRecording(String location) {
        if (location==null || location.isEmpty()) return;
        try {
            if (player!=null) player.release();
            player=MediaPlayer.create(this,Uri.parse(location));
            if (player!=null) {
                MediaPlayer current=player;
                current.setOnCompletionListener(done->{done.release();if(player==done)player=null;});
                current.start();
            }
        } catch (RuntimeException ignored) {
            if (player!=null) { player.release(); player=null; }
        }
    }

    private void postAlert(int index,int value,int threshold) {
        if (!notifications.areNotificationsEnabled()) return;
        String device=index<0?"本机设备":"电脑端设备 "+(index+1);
        int notificationId=index<0?201:202+index;
        Notification alert=new Notification.Builder(this,ALERT_CHANNEL)
            .setSmallIcon(R.drawable.status)
            .setContentTitle(device+"电量告警")
            .setContentText("当前电量 "+value+"%，已低于 "+threshold+"% 阈值")
            .setAutoCancel(true)
            .build();
        notifications.notify(notificationId,alert);
    }

    private void publishDevicesText() {
        StringBuilder text=new StringBuilder();
        text.append("本机设备  ");
        if (level<0) text.append("—");
        else text.append(level).append('%').append(charging?"（充电中）":"");
        text.append("\n电脑端设备");
        boolean any=false;
        for (int i=0;i<deviceLevels.length;i++) {
            if (!deviceKnown[i]) continue;
            any=true;
            text.append("\n设备 ").append(i+1).append("  ");
            if (deviceLevels[i]<0) text.append("—");
            else text.append(deviceLevels[i]).append('%');
            if (deviceCharging[i]) text.append("（充电中）");
        }
        if (!any) text.append("  暂无已回传读数");
        devicesText=text.toString();
    }

    @Override public void onDestroy() {
        generation++;
        running=false;
        forceRequested.set(false);
        DatagramSocket socket=activeSocket;
        if (socket!=null) socket.close();
        if (registered) {
            unregisterReceiver(receiver);
            registered=false;
        }
        io.shutdownNow();
        if (wakeLock!=null && wakeLock.isHeld()) wakeLock.release();
        if (wifiLock!=null && wifiLock.isHeld()) wifiLock.release();
        if (player!=null) { player.release(); player=null; }
        status="同步已停止";
        devicesText="本机设备：同步已停止\n电脑端设备：停止接收";
        level=-1;
        charging=false;
        Arrays.fill(deviceLevels,-1);
        Arrays.fill(deviceKnown,false);
        Arrays.fill(deviceCharging,false);
        Arrays.fill(deviceKeys,0);
        lastLevels.clear();
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
