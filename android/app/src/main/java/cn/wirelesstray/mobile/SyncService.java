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
    private static final String ALERT_CHANNEL="battery_alerts";
    private boolean inFlight;
    static volatile boolean activityVisible;
    private long lastTick, expectedTick, testDue, nextLocalRead;
    private final Map<Long,Integer> observedBands=new HashMap<>();
    private int lastYellow=-1,lastRed=-1;
    private volatile boolean destroyed;
    private android.os.HandlerThread worker;
    private final Map<Long,String> lastCheck=new HashMap<>();
    private final Runnable backgroundTest=this::runBackgroundTest;
    private void runBackgroundTest(){
        DebugLog.add(this,"TEST deadline reached lateMs="+Math.max(0,android.os.SystemClock.elapsedRealtime()-testDue)+" activityVisible="+activityVisible+runtimeState());
        if(!running || destroyed)return;
        soundBands.remove(SELF); retryAfter.remove(SELF);
        DebugLog.add(this,"TEST explicit reset (not a real threshold crossing)");
        readBattery(registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED)));
        if(level>=0)updateDevice(SELF,level,charging);
    }
    static volatile String status="未启动";
    static volatile boolean running;
    static volatile String devicesText="本机设备\n同步开始后显示";
    static final Map<Long,Integer> deviceLevels=new java.util.concurrent.ConcurrentHashMap<>();
    static final long SELF=0;
    private int remoteSeconds=120, refreshSerial=-1;
    private int failures;
    private long lastConfirmed;
    private ConnectivityManager.NetworkCallback networkCallback;
    private final Map<Long,Long> seen=new HashMap<>();
    private long nextRead=0;
    private Handler ui;
    private final ExecutorService io=Executors.newSingleThreadExecutor();
    private NotificationManager notifications;
    private Protocol target;
    private int level=-1;
    private boolean charging, registered;
    private volatile int generation;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;

    private MediaPlayer player;
    private android.media.AudioFocusRequest focusRequest;
    private AudioJob activeJob;
    private final Runnable audioTimeout=()->{if(activeJob!=null){DebugLog.add(this,"audio timeout");finishAudio(activeJob,false);}};
    private void releaseFocus(){
        if(focusRequest!=null){getSystemService(android.media.AudioManager.class).abandonAudioFocusRequest(focusRequest);focusRequest=null;}
    }
    private String runtimeState(){PowerManager pm=getSystemService(PowerManager.class);return " interactive="+pm.isInteractive()+" idle="+pm.isDeviceIdleMode()+" wakeHeld="+(wakeLock!=null&&wakeLock.isHeld())+" batteryExempt="+pm.isIgnoringBatteryOptimizations(getPackageName());}

    private static final class AudioJob { final long id; final int band; final String path; AudioJob(long i,int b,String p){id=i;band=b;path=p;} }
    private final java.util.ArrayDeque<AudioJob> audioQueue=new java.util.ArrayDeque<>();
    private final Map<Long,Integer> pending=new HashMap<>();
    private final Map<Long,Long> retryAfter=new HashMap<>();
    private void finishAudio(AudioJob job,boolean ok) {
        ui.removeCallbacks(audioTimeout);
        activeJob=null;
        if(player!=null) {player.release();player=null;}
        releaseFocus();
        pending.remove(job.id);
        if(ok && activeBand(job.id)==job.band) soundBands.put(job.id,job.band);
        else retryAfter.put(job.id,android.os.SystemClock.elapsedRealtime()+10000);
        DebugLog.add(this,"audio result id="+job.id+" band="+job.band+" success="+ok);
        playNext();
    }
    static final Map<Long,String> names=new java.util.concurrent.ConcurrentHashMap<>();
    private final Map<Long,Integer> soundBands=new HashMap<>(), noticeBands=new HashMap<>();
    private void playNext() {
        if(destroyed || player!=null || audioQueue.isEmpty()) return;
        AudioJob job=audioQueue.remove();
        activeJob=job;
        String path=job.path;
        DebugLog.add(this,"audio prepare id="+job.id+" band="+job.band+runtimeState());
        try {
            android.media.AudioAttributes attributes=new android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_MEDIA).setContentType(android.media.AudioAttributes.CONTENT_TYPE_SPEECH).build();
            focusRequest=new android.media.AudioFocusRequest.Builder(android.media.AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK).setAudioAttributes(attributes).setOnAudioFocusChangeListener(change->{if(activeJob==job && (change==android.media.AudioManager.AUDIOFOCUS_LOSS || change==android.media.AudioManager.AUDIOFOCUS_LOSS_TRANSIENT))finishAudio(job,false);},ui).build();
            int focus=getSystemService(android.media.AudioManager.class).requestAudioFocus(focusRequest);
            DebugLog.add(this,"audio focus="+focus+runtimeState());
            if(focus!=android.media.AudioManager.AUDIOFOCUS_REQUEST_GRANTED){finishAudio(job,false);return;}
            player=new MediaPlayer();
            player.setWakeMode(this,PowerManager.PARTIAL_WAKE_LOCK);
            player.setAudioAttributes(attributes);
            ui.postDelayed(audioTimeout,30000);
            player.setDataSource(new java.io.File(android.net.Uri.parse(path).getPath()).getAbsolutePath());
            player.setOnCompletionListener(m->{if(!destroyed && player==m)finishAudio(job,true);});
            player.setOnErrorListener((m,a,b)->{android.util.Log.e("WirelessTray","Playback error "+a+":"+b);DebugLog.add(this,"audio error id="+job.id+" what="+a+" extra="+b);if(player==m)finishAudio(job,false);return true;});
            player.setOnPreparedListener(m->{if(destroyed || player!=m)return;try {m.start();DebugLog.add(this,"audio started id="+job.id);}catch(RuntimeException e){DebugLog.add(this,"audio start error "+e.getClass().getSimpleName());finishAudio(job,false);}}); player.prepareAsync();
        } catch(Exception e) {android.util.Log.e("WirelessTray","Cannot play recording",e);DebugLog.add(this,"audio exception "+e.getClass().getSimpleName());finishAudio(job,false);}
    }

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
        PowerManager power=getSystemService(PowerManager.class);
        if(!power.isIgnoringBatteryOptimizations(getPackageName())) text+=" · 建议关闭电池优化";
        status=text;
        if (notifications.areNotificationsEnabled()) notifications.notify(ID,notification(text));
    }
    @Override public IBinder onBind(Intent intent) {return null;}
    @Override public void onCreate() {
        super.onCreate();
        worker=new android.os.HandlerThread("WirelessTray-monitor");
        worker.start();
        ui=new Handler(worker.getLooper());
        notifications=getSystemService(NotificationManager.class);
        PowerManager power=getSystemService(PowerManager.class);
        wakeLock=power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"WirelessTray:sync");
        WifiManager wifi=getSystemService(WifiManager.class);
        wifiLock=wifi.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF,"WirelessTray:wifi");
        notifications.createNotificationChannel(new NotificationChannel(CHANNEL,"电量同步",NotificationManager.IMPORTANCE_LOW));
        notifications.createNotificationChannel(new NotificationChannel(ALERT_CHANNEL,"电量阈值提醒",NotificationManager.IMPORTANCE_HIGH));
        networkCallback=new ConnectivityManager.NetworkCallback(){
            @Override public void onAvailable(Network network){ui.post(()->{if(running && !destroyed)schedule(0);});}
            @Override public void onLost(Network network){ui.post(()->{if(running && !destroyed)schedule(0);});}
        };
        getSystemService(ConnectivityManager.class).registerNetworkCallback(new android.net.NetworkRequest.Builder().addTransportType(NetworkCapabilities.TRANSPORT_WIFI).build(),networkCallback);
    }
    @Override public int onStartCommand(Intent intent,int flags,int id) {
        if (intent!=null && "stop".equals(intent.getAction())) {stopSelf();return START_NOT_STICKY;}
        if(intent!=null && "debug_test".equals(intent.getAction()) && running){
            ui.post(()->{if(!running || destroyed)return;ui.removeCallbacks(backgroundTest);testDue=android.os.SystemClock.elapsedRealtime()+20000;ui.postDelayed(backgroundTest,20000);
            DebugLog.add(this,"TEST armed 20s: actual self battery, reset self alert only at deadline");});return START_STICKY;
        }
        status="正在连接电脑…";
        if (Build.VERSION.SDK_INT>=29)
            startForeground(ID,notification(status),ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE | ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        else startForeground(ID,notification(status));
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        final Protocol configured;
        try {configured=new Protocol(prefs.getString("host",""),prefs.getString("code",""));}
        catch (IllegalArgumentException e) {stopSelf();return START_NOT_STICKY;}
        IntentFilter filter=new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
        if (!registered) {
            if (Build.VERSION.SDK_INT>=33) registerReceiver(receiver,filter,null,ui,Context.RECEIVER_NOT_EXPORTED);
            else registerReceiver(receiver,filter,null,ui);
            registered=true;
        }
        ui.post(()->{if(destroyed)return;target=configured;generation++;
        remoteSeconds=prefs.getInt("interval",120);refreshSerial=-1;nextRead=0;
        running=true;
        DebugLog.add(this,"foreground service started types=connectedDevice|mediaPlayback"+runtimeState());
        if (wakeLock!=null && !wakeLock.isHeld()) wakeLock.acquire();
        if (wifiLock!=null && !wifiLock.isHeld()) wifiLock.acquire();
        schedule(0);
        });
        return START_STICKY;
    }
    private boolean readBattery(Intent it) {
        int next=it==null || !it.getBooleanExtra(BatteryManager.EXTRA_PRESENT,true)?-1:Protocol.percent(it.getIntExtra(BatteryManager.EXTRA_LEVEL,-1),
                                              it.getIntExtra(BatteryManager.EXTRA_SCALE,-1));
        int state=it==null?0:it.getIntExtra(BatteryManager.EXTRA_STATUS,0);
        boolean plugged=state==BatteryManager.BATTERY_STATUS_CHARGING || state==BatteryManager.BATTERY_STATUS_FULL;
        boolean changed=level!=next || charging!=plugged;
        if(next>=0 && next!=level) DebugLog.add(this,"battery level "+level+" -> "+next);
        level=next;charging=plugged;
        return changed;
    }
    private final BroadcastReceiver receiver=new BroadcastReceiver(){
        @Override public void onReceive(Context context,Intent it) {
            if (!destroyed && running && readBattery(it)) {if(level>=0) updateDevice(SELF,level,charging);schedule(0); }
        }
    };
    private long interval() {
        int value=getSharedPreferences("settings",MODE_PRIVATE).getInt("interval",120);
        return Math.max(1000L,Math.min(120000L,value*1000L));
    }
    private void schedule(long delay) {
        if(destroyed)return;
        ui.removeCallbacks(send);
        expectedTick=android.os.SystemClock.elapsedRealtime()+delay;
        ui.postDelayed(send,delay);
    }
    private int activeBand(long index){
        int value=deviceLevels.getOrDefault(index,-1);
        SharedPreferences p=getSharedPreferences("settings",MODE_PRIVATE);
        return value<0?0:value<=p.getInt("red",15)?2:value<=p.getInt("yellow",30)?1:0;
    }
    private void alert(long index,int level) {
        SharedPreferences p=getSharedPreferences("settings",MODE_PRIVATE);
        int yellow=p.getInt("yellow",30), red=p.getInt("red",15);
        if(level<0 || level>100 || red<0 || yellow>100 || red>=yellow) return;
        if(yellow!=lastYellow || red!=lastRed){
            soundBands.clear(); noticeBands.clear(); observedBands.clear(); retryAfter.clear(); lastCheck.clear();
            lastYellow=yellow;lastRed=red;
            DebugLog.add(this,"threshold configuration changed yellow="+yellow+" red="+red);
        }
        int band=level<=red?2:level<=yellow?1:0;
        Integer prior=observedBands.put(index,band);
        if(prior==null || prior!=band){
            DebugLog.add(this,"band transition id="+index+" level="+level+" yellow="+yellow+" red="+red+" from="+prior+" to="+band+runtimeState());
            if(prior!=null && band>prior){soundBands.put(index,Math.min(soundBands.getOrDefault(index,0),prior));retryAfter.remove(index);}
        }
        boolean soundEnabled=p.getBoolean("sound_"+index,p.getBoolean("sound",false));
        boolean notifyEnabled=p.getBoolean("notify_"+index,p.getBoolean("notify",true));
        int oldSound=soundBands.getOrDefault(index,0),oldNotice=noticeBands.getOrDefault(index,0);
        String path=p.getString("recording","");
        if(!path.isEmpty() && !new java.io.File(android.net.Uri.parse(path).getPath()).isFile()) path="";
        String decision=!soundEnabled?"disabled":band==0?"normal":band<=oldSound?"already_completed":path.isEmpty()?"missing_file":pending.containsKey(index)?"pending":android.os.SystemClock.elapsedRealtime()<retryAfter.getOrDefault(index,0L)?"retry_wait":"enqueue";
        String check="decision id="+index+" band="+band+" previous="+oldSound+" reason="+decision;
        if(!check.equals(lastCheck.put(index,check))) DebugLog.add(this,check+" level="+level+" yellow="+yellow+" red="+red+" visible="+activityVisible);
        if(!soundEnabled || band<oldSound) soundBands.put(index,soundEnabled?band:0);
        noticeBands.put(index,notifyEnabled&&notifications.areNotificationsEnabled()?band:0);
        if(soundEnabled && band>oldSound && !path.isEmpty() && !pending.containsKey(index) && android.os.SystemClock.elapsedRealtime()>=retryAfter.getOrDefault(index,0L)) {pending.put(index,band);audioQueue.add(new AudioJob(index,band,path));DebugLog.add(this,"audio queued id="+index);playNext();}
        if (notifyEnabled && band>oldNotice && notifications.areNotificationsEnabled()) {
            notifications.notify("device-"+index,200,new Notification.Builder(this,ALERT_CHANNEL)
                .setSmallIcon(R.drawable.status).setContentTitle("电量阈值提醒")
                .setContentText(deviceName(index)+" 电量 "+level+"%")
                .setAutoCancel(true).build());
        }
    }
    static String deviceName(long id) {return names.getOrDefault(id,id==SELF?"本机":"设备 "+Long.toUnsignedString(id,16));}
    private void updateDevice(long index,int value,boolean power) {
        deviceLevels.put(index,value);
        seen.put(index,android.os.SystemClock.elapsedRealtime());
        StringBuilder text=new StringBuilder("本机设备  ").append(level).append("%").append(charging?"  充电中":"");
        synchronized (soundBands) {
            alert(index,value);
            text.append("\n电脑端设备");
            for (Map.Entry<Long,Integer> e:deviceLevels.entrySet()) if(e.getKey()!=SELF) text.append("\n").append(deviceName(e.getKey())).append("  ").append(e.getValue()).append("%");
        }
        devicesText=text.toString();
    }
    private final Runnable send=()->{
        if(!running || destroyed)return;
        long now=android.os.SystemClock.elapsedRealtime();
        long late=now-expectedTick;
        if(late>3000){DebugLog.add(this,"monitor delayMs="+late+runtimeState());nextRead=0;}
        schedule(2000);
        if(now-lastTick>=300000){DebugLog.add(this,"service heartbeat activityVisible="+activityVisible+runtimeState());lastTick=now;}
        for(Map.Entry<Long,Long> e:seen.entrySet()) if(e.getKey()!=SELF && android.os.SystemClock.elapsedRealtime()-e.getValue()>90000) deviceLevels.put(e.getKey(),-1);
        // Refresh the sticky system reading after sleep even if a change broadcast was deferred.
        if(now>=nextLocalRead || now>=nextRead || level<0) {
            Intent battery=registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            if(battery!=null)readBattery(battery);
            int capacity=getSystemService(BatteryManager.class).getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY);
            if(capacity>=0 && capacity<=100 && capacity!=level){DebugLog.add(this,"capacity poll "+level+" -> "+capacity);level=capacity;}
            nextLocalRead=now+5000;nextRead=now+Math.max(1000L,remoteSeconds*1000L);
        }
        for(Map.Entry<Long,Integer> e:deviceLevels.entrySet()) if(e.getKey()!=SELF && e.getValue()>=0) alert(e.getKey(),e.getValue());
        if (level<0) {display("暂时无法读取系统电量");return;}
        updateDevice(SELF,level,charging);
        if (inFlight) return;
        Protocol dest=target;
        int percent=level, session=generation;
        boolean power=charging;
        inFlight=true;
        io.execute(()->{
            if (generation!=session) { ui.post(()->inFlight=false); return; }
            String result=sync(dest,percent,power,session);
            ui.post(()->{inFlight=false; if (!destroyed && running && generation==session) { if(result.endsWith("电脑已确认")){ failures=0; lastConfirmed=android.os.SystemClock.elapsedRealtime(); display(result); } else { failures++; display(lastConfirmed>0 && android.os.SystemClock.elapsedRealtime()-lastConfirmed<90000 ? "连接波动，正在重试（"+failures+"）" : result); } if(nextRead==0) schedule(0); }});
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
    private String sync(Protocol dest,int percent,boolean power,int session) {
        try (DatagramSocket socket=new DatagramSocket()) {
            Network wifi=wifi();
            if (wifi==null) return "等待 Wi-Fi 连接";
            wifi.bindSocket(socket);
            if (dest.exchange(socket,Protocol.payload(System.currentTimeMillis(),percent,power))) {
                for (int i=0;i<129;i++) try {
                    Protocol.Status update=dest.receiveStatus(socket);
                    if (update==null) continue;
                    if(update.seconds>0) {ui.post(()->{if(!destroyed && running && generation==session){if(remoteSeconds!=update.seconds || refreshSerial!=update.refresh){remoteSeconds=update.seconds;refreshSerial=update.refresh;nextRead=0;schedule(0);}}});continue;}
                    ui.post(()->{if (!destroyed && running && generation==session) {long own=0xcbf29ce484222325L; for(char c:("MOBILE-"+dest.slot).toCharArray()){own^=c;own*=0x100000001b3L;} if(update.name!=null) names.put(update.index==own?SELF:update.index,update.name); else if(update.index!=own) updateDevice(update.index,update.level,update.charging);}});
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
        destroyed=true;
        running=false;
        status="同步已停止";
        generation++;
        if(networkCallback!=null)getSystemService(ConnectivityManager.class).unregisterNetworkCallback(networkCallback);
        if (registered) {unregisterReceiver(receiver);registered=false;}
        ui.post(()->{
        DebugLog.add(this,"service destroyed"+runtimeState());
        audioQueue.clear();
        activeJob=null;
        releaseFocus();
        ui.removeCallbacksAndMessages(null);
        io.shutdownNow();
        if (wakeLock!=null && wakeLock.isHeld()) wakeLock.release();
        if (wifiLock!=null && wifiLock.isHeld()) wifiLock.release();
        if (player!=null) { player.release(); player=null; }
        worker.quitSafely();
        });
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
