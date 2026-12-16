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
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.media.MediaPlayer;
import android.net.wifi.WifiManager;
import java.util.HashMap;
import java.util.Map;
import java.io.IOException;
import java.net.DatagramSocket;
import java.net.SocketTimeoutException;
import java.security.GeneralSecurityException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class SyncService extends Service {
    private static final String CHANNEL="battery_sync";
    private static final int ID=102;
    static volatile String status="未启动";
    static volatile boolean running;
    static volatile String devicesText="本机设备\n同步开始后显示";
    static final int[] deviceLevels=new int[64];
    static { java.util.Arrays.fill(deviceLevels,-1); }
    private final Handler ui=new Handler(Looper.getMainLooper());
    private final ExecutorService io=Executors.newSingleThreadExecutor();
    private NotificationManager notifications;
    private Protocol target;
    private int level=-1;
    private boolean charging, registered;
    private volatile int generation;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;
    private final Map<Integer,Integer> lastLevels=new HashMap<>();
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
        if (notifications.areNotificationsEnabled()) notifications.notify(ID,notification(text));
    }
    @Override public IBinder onBind(Intent intent) {return null;}
    @Override public void onCreate() {
        super.onCreate();
        notifications=getSystemService(NotificationManager.class);
        PowerManager power=getSystemService(PowerManager.class);
        wakeLock=power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"WirelessTray:sync");
        WifiManager wifi=getSystemService(WifiManager.class);
        wifiLock=wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF,"WirelessTray:wifi");
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL,"电量同步",NotificationManager.IMPORTANCE_LOW));
    }
    @Override public int onStartCommand(Intent intent,int flags,int id) {
        if (intent!=null && "stop".equals(intent.getAction())) {stopSelf();return START_NOT_STICKY;}
        status="正在连接电脑…";
        if (Build.VERSION.SDK_INT>=29)
            startForeground(ID,notification(status),ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
        else startForeground(ID,notification(status));
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        try {target=new Protocol(prefs.getString("host",""),prefs.getString("code",""));}
        catch (IllegalArgumentException e) {stopSelf();return START_NOT_STICKY;}
        generation++;
        running=true;
        if (wakeLock!=null && !wakeLock.isHeld()) wakeLock.acquire();
        if (wifiLock!=null && !wifiLock.isHeld()) wifiLock.acquire();
        IntentFilter filter=new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
        if (!registered) {
            if (Build.VERSION.SDK_INT>=33) registerReceiver(receiver,filter,Context.RECEIVER_NOT_EXPORTED);
            else registerReceiver(receiver,filter);
            registered=true;
        }
        schedule(0);
        return START_STICKY;
    }
    private boolean readBattery(Intent it) {
        int next=it==null || !it.getBooleanExtra(BatteryManager.EXTRA_PRESENT,true)?-1:Protocol.percent(it.getIntExtra(BatteryManager.EXTRA_LEVEL,-1),
                                              it.getIntExtra(BatteryManager.EXTRA_SCALE,-1));
        int state=it==null?0:it.getIntExtra(BatteryManager.EXTRA_STATUS,0);
        boolean plugged=state==BatteryManager.BATTERY_STATUS_CHARGING || state==BatteryManager.BATTERY_STATUS_FULL;
        boolean changed=level!=next || charging!=plugged;
        level=next;charging=plugged;
        return changed;
    }
    private final BroadcastReceiver receiver=new BroadcastReceiver(){
        @Override public void onReceive(Context context,Intent it) {
            if (readBattery(it)) schedule(1500);
        }
    };
    private long interval() {
        int value=getSharedPreferences("settings",MODE_PRIVATE).getInt("interval",120);
        return Math.max(1000L,Math.min(86400000L,value*1000L));
    }
    private void schedule(long delay) {
        ui.removeCallbacks(send);
        ui.postDelayed(send,delay);
    }
    private void alert(int index,int level) {
        SharedPreferences p=getSharedPreferences("settings",MODE_PRIVATE);
        int yellow=p.getInt("yellow",30), red=p.getInt("red",15);
        int threshold=level<red?red:level<yellow?yellow:0;
        int previous=lastLevels.containsKey(index)?lastLevels.get(index):101;
        if (threshold==0) { lastLevels.put(index,level); return; }
        if (previous<threshold) { lastLevels.put(index,level); return; }
        lastLevels.put(index,level);
        boolean soundEnabled=p.getBoolean("sound_"+index,p.getBoolean("sound",false));
        boolean notifyEnabled=p.getBoolean("notify_"+index,p.getBoolean("notify",true));
        if (soundEnabled) {
            String path=p.getString("recording","");
            if (!path.isEmpty()) try { if (player!=null) player.release(); player=MediaPlayer.create(this,android.net.Uri.parse(path)); if (player!=null) player.start(); } catch (RuntimeException ignored) {}
        }
        if (notifyEnabled && notifications.areNotificationsEnabled()) {
            display("设备 "+(index+1)+" 电量达到 "+threshold+"% 阈值");
        }
    }
    private void updateDevice(int index,int value,boolean power) {
        if (index>=0 && index<deviceLevels.length) deviceLevels[index]=value;
        StringBuilder text=new StringBuilder("本机设备  ").append(level).append("%").append(power?"  充电中":"");
        synchronized (lastLevels) {
            alert(index,value);
            text.append("\n电脑端设备");
            for (Map.Entry<Integer,Integer> e:lastLevels.entrySet()) text.append("\n设备 ").append(e.getKey()+1).append("  ").append(e.getValue()).append("%");
        }
        devicesText=text.toString();
    }
    private final Runnable send=()->{
        schedule(interval());
        // Refresh the sticky system reading after sleep even if a change broadcast was deferred.
        readBattery(registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
        if (level<0) {display("暂时无法读取系统电量");return;}
        Protocol dest=target;
        int percent=level, session=generation;
        boolean power=charging;
        io.execute(()->{
            if (generation!=session) return;
            String result=sync(dest,percent,power);
            ui.post(()->{if (generation==session) { updateDevice(0,percent,power); display(result); }});
        });
    };

    @SuppressWarnings("deprecation")
    private Network wifi() {
        ConnectivityManager manager=getSystemService(ConnectivityManager.class);
        for (Network network:manager.getAllNetworks()) {
            NetworkCapabilities cap=manager.getNetworkCapabilities(network);
            if (cap!=null && cap.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) &&
                !cap.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return network;
        }
        return null;
    }
    private String sync(Protocol dest,int percent,boolean power) {
        try (DatagramSocket socket=new DatagramSocket()) {
            Network wifi=wifi();
            if (wifi==null) return "等待 Wi-Fi 连接";
            wifi.bindSocket(socket);
            if (dest.exchange(socket,Protocol.payload(System.currentTimeMillis(),percent,power))) {
                for (int i=0;i<32;i++) try {
                    Protocol.Status update=dest.receiveStatus(socket);
                    if (update==null) continue;
                    final int index=update.index;
                    ui.post(()->updateDevice(index,update.level,update.charging));
                } catch (SocketTimeoutException done) { break; }
                String time=new SimpleDateFormat("HH:mm:ss",Locale.CHINA).format(new Date());
                return Protocol.NAMES[dest.slot-1]+"  ·  "+percent+"%"+(power?"  充电中":"")+"  ·  "+time+" 电脑已确认";
            }
            return "未通过电脑确认，请核对配对码";
        } catch (SocketTimeoutException e) {
            return "电脑未确认，请检查地址、配对码、防火墙和两端时间";
        } catch (GeneralSecurityException e) {
            return "加密或校验失败，请核对配对码";
        } catch (IOException | RuntimeException e) {
            return "无法连接电脑，请检查 Wi-Fi 和局域网访问权限";
        }
    }
    @Override public void onDestroy() {
        generation++;
        ui.removeCallbacksAndMessages(null);
        if (registered) unregisterReceiver(receiver);
        io.shutdownNow();
        running=false;
        status="同步已停止";
        if (wakeLock!=null && wakeLock.isHeld()) wakeLock.release();
        if (wifiLock!=null && wifiLock.isHeld()) wifiLock.release();
        if (player!=null) { player.release(); player=null; }
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
