package cn.wirelesstray.mobile;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.media.MediaRecorder;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.method.PasswordTransformationMethod;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.util.HashSet;
import java.util.Set;

public final class MainActivity extends Activity {
    private static final int REQUEST_NOTIFICATIONS=1, REQUEST_AUDIO=2;
    private final Handler ui=new Handler(Looper.getMainLooper());
    private TextView status,batteryList;
    private LinearLayout deviceSettings;
    private Button start,stop,record;
    private EditText interval,yellow,red;
    private CheckBox sound,notify;
    private MediaRecorder recorder;
    private File recording;

    private final Runnable update=new Runnable() {
        @Override public void run() {
            status.setText(SyncService.status);
            batteryList.setText(SyncService.devicesText);
            refreshDeviceSettings();
            SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
            if (!interval.hasFocus()) interval.setText(String.valueOf(prefs.getInt("interval",120)));
            start.setText(SyncService.running?"保存并立即同步":"开始同步");
            stop.setEnabled(SyncService.running);
            ui.postDelayed(this,1000);
        }
    };

    private void addDeviceControls(String key,String label,boolean defaultSound,boolean defaultNotify,
                                   SharedPreferences prefs) {
        String soundTag="sound"+key, notifyTag="notify"+key;
        CheckBox soundRow=deviceSettings.findViewWithTag(soundTag);
        if (soundRow==null) {
            soundRow=new CheckBox(this);
            soundRow.setTag(soundTag);
            soundRow.setText(label+" · 播放告警录音");
            soundRow.setChecked(prefs.getBoolean(soundTag,defaultSound));
            soundRow.setOnCheckedChangeListener((button,on)->
                prefs.edit().putBoolean(soundTag,on).apply());
            deviceSettings.addView(soundRow);
        } else {
            soundRow.setText(label+" · 播放告警录音");
            boolean wanted=prefs.getBoolean(soundTag,defaultSound);
            if (soundRow.isChecked()!=wanted) soundRow.setChecked(wanted);
        }
        CheckBox notifyRow=deviceSettings.findViewWithTag(notifyTag);
        if (notifyRow==null) {
            notifyRow=new CheckBox(this);
            notifyRow.setTag(notifyTag);
            notifyRow.setText(label+" · 弹出阈值通知");
            notifyRow.setChecked(prefs.getBoolean(notifyTag,defaultNotify));
            notifyRow.setOnCheckedChangeListener((button,on)->
                prefs.edit().putBoolean(notifyTag,on).apply());
            deviceSettings.addView(notifyRow);
        } else {
            notifyRow.setText(label+" · 弹出阈值通知");
            boolean wanted=prefs.getBoolean(notifyTag,defaultNotify);
            if (notifyRow.isChecked()!=wanted) notifyRow.setChecked(wanted);
        }
    }

    private void refreshDeviceSettings() {
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        String local=SyncService.level<0?"本机设备（—）":"本机设备（"+SyncService.level+"%）";
        Set<String> keep=new HashSet<>();
        addDeviceControls("_local",local,prefs.getBoolean("sound",false),
                          prefs.getBoolean("notify",true),prefs);
        keep.add("sound_local");
        keep.add("notify_local");
        for (int i=0;i<SyncService.deviceLevels.length;i++) {
            if (!SyncService.deviceKnown[i] || SyncService.deviceKeys[i]==0) continue;
            String suffix="_"+Long.toHexString(SyncService.deviceKeys[i]);
            String soundTag="sound"+suffix,notifyTag="notify"+suffix;
            keep.add(soundTag);
            keep.add(notifyTag);
            int value=SyncService.deviceLevels[i];
            String label="电脑端设备 "+(i+1)+"（"+(value<0?"离线":value+"%")+"）";
            addDeviceControls(suffix,label,prefs.getBoolean("sound",false),
                              prefs.getBoolean("notify",true),prefs);
        }
        // Remove settings controls for devices no longer present in the returned list.
        for (int i=deviceSettings.getChildCount()-1;i>0;i--) {
            View child=deviceSettings.getChildAt(i);
            Object tag=child.getTag();
            if (tag instanceof String && (((String)tag).startsWith("sound_") ||
                ((String)tag).startsWith("notify_")) && !keep.contains((String)tag))
                deviceSettings.removeViewAt(i);
        }
    }

    private int value(EditText field,int fallback,int min,int max) {
        try {
            int n=Integer.parseInt(field.getText().toString());
            return n>=min&&n<=max?n:fallback;
        } catch (RuntimeException ignored) {
            return fallback;
        }
    }

    private boolean save(SharedPreferences prefs) {
        int yellowValue=value(yellow,30,1,100);
        int redValue=value(red,15,0,99);
        if (redValue>=yellowValue) {
            Toast.makeText(this,"黄色阈值必须大于红色阈值",Toast.LENGTH_LONG).show();
            return false;
        }
        prefs.edit()
            .putInt("interval",value(interval,120,1,86400))
            .putInt("yellow",yellowValue)
            .putInt("red",redValue)
            .putBoolean("sound",sound.isChecked())
            .putBoolean("notify",notify.isChecked())
            .apply();
        return true;
    }

    private void setAllDeviceDefaults(boolean soundEnabled,boolean notifyEnabled) {
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        SharedPreferences.Editor edit=prefs.edit()
            .putBoolean("sound",soundEnabled).putBoolean("notify",notifyEnabled)
            .putBoolean("sound_local",soundEnabled).putBoolean("notify_local",notifyEnabled);
        for (int i=0;i<SyncService.deviceKnown.length;i++) if (SyncService.deviceKnown[i] && SyncService.deviceKeys[i]!=0) {
            String suffix=Long.toHexString(SyncService.deviceKeys[i]);
            edit.putBoolean("sound_"+suffix,soundEnabled).putBoolean("notify_"+suffix,notifyEnabled);
        }
        edit.apply();
        refreshDeviceSettings();
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.main);
        View root=findViewById(R.id.root);
        if (Build.VERSION.SDK_INT>=35) {
            root.setOnApplyWindowInsetsListener((view,insets)->{
                android.graphics.Insets edge=insets.getInsets(
                    android.view.WindowInsets.Type.systemBars()|
                    android.view.WindowInsets.Type.displayCutout()|
                    android.view.WindowInsets.Type.ime());
                view.setPadding(edge.left,edge.top,edge.right,edge.bottom);
                return insets;
            });
            root.requestApplyInsets();
        }
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        EditText host=findViewById(R.id.host),code=findViewById(R.id.code);
        interval=findViewById(R.id.interval);
        yellow=findViewById(R.id.yellow);
        red=findViewById(R.id.red);
        sound=findViewById(R.id.sound);
        notify=findViewById(R.id.notify);
        deviceSettings=findViewById(R.id.deviceSettings);
        status=findViewById(R.id.status);
        batteryList=findViewById(R.id.batteryList);
        start=findViewById(R.id.start);
        stop=findViewById(R.id.stop);
        record=findViewById(R.id.record);
        interval.setText(String.valueOf(prefs.getInt("interval",120)));
        yellow.setText(String.valueOf(prefs.getInt("yellow",30)));
        red.setText(String.valueOf(prefs.getInt("red",15)));
        sound.setChecked(prefs.getBoolean("sound",false));
        notify.setChecked(prefs.getBoolean("notify",true));
        sound.setOnCheckedChangeListener((button,on)->setAllDeviceDefaults(on,notify.isChecked()));
        notify.setOnCheckedChangeListener((button,on)->setAllDeviceDefaults(sound.isChecked(),on));
        host.setText(prefs.getString("host",""));
        code.setText(prefs.getString("code",""));

        CheckBox show=findViewById(R.id.show);
        show.setOnCheckedChangeListener((button,on)->{
            code.setTransformationMethod(on?null:PasswordTransformationMethod.getInstance());
            code.setSelection(code.length());
        });
        start.setOnClickListener(view->{
            String address=host.getText().toString().trim();
            String pairingCode=code.getText().toString().trim();
            try {
                new Protocol(address,pairingCode);
                if (!save(prefs)) return;
                prefs.edit().putString("host",address).putString("code",pairingCode).apply();
                startForegroundService(new Intent(this,SyncService.class));
                if (Build.VERSION.SDK_INT>=33 &&
                    checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)
                    requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},REQUEST_NOTIFICATIONS);
            } catch (IllegalArgumentException error) {
                Toast.makeText(this,error.getMessage(),Toast.LENGTH_LONG).show();
            } catch (RuntimeException error) {
                Toast.makeText(this,"无法启动同步，请检查系统的后台运行限制",Toast.LENGTH_LONG).show();
            }
        });
        stop.setOnClickListener(view->stopService(new Intent(this,SyncService.class)));
        record.setOnClickListener(view->record());
        refreshDeviceSettings();
    }

    private void record() {
        if (Build.VERSION.SDK_INT>=23 &&
            checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO},REQUEST_AUDIO);
            return;
        }
        try {
            recording=new File(getFilesDir(),"battery-alert.m4a");
            if (recorder!=null) {
                recorder.release();
                recorder=null;
            }
            recorder=Build.VERSION.SDK_INT>=31?new MediaRecorder(this):new MediaRecorder();
            recorder.setAudioSource(MediaRecorder.AudioSource.MIC);
            recorder.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4);
            recorder.setAudioEncoder(MediaRecorder.AudioEncoder.AAC);
            recorder.setAudioEncodingBitRate(64000);
            recorder.setAudioSamplingRate(22050);
            recorder.setOutputFile(recording.getAbsolutePath());
            recorder.prepare();
            recorder.start();
            record.setEnabled(false);
            record.setText("录音中…（5 秒后自动保存）");
            ui.postDelayed(()->finishRecording(),5000);
        } catch (Exception error) {
            releaseRecorder();
            record.setEnabled(true);
            record.setText("录制 / 更新告警录音");
            Toast.makeText(this,"无法录音，请检查麦克风权限和设备",Toast.LENGTH_LONG).show();
        }
    }

    private void finishRecording() {
        if (recorder==null) return;
        try {
            recorder.stop();
            SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
            SharedPreferences.Editor edit=prefs.edit()
                .putString("recording",android.net.Uri.fromFile(recording).toString())
                .putBoolean("sound",true).putBoolean("sound_local",true);
            for (int i=0;i<SyncService.deviceKnown.length;i++)
                if (SyncService.deviceKnown[i] && SyncService.deviceKeys[i]!=0)
                    edit.putBoolean("sound_"+Long.toHexString(SyncService.deviceKeys[i]),true);
            edit.apply();
            sound.setChecked(true);
            Toast.makeText(this,"告警录音已保存",Toast.LENGTH_SHORT).show();
        } catch (RuntimeException error) {
            Toast.makeText(this,"录音时间过短或录音失败，请重试",Toast.LENGTH_LONG).show();
        } finally {
            releaseRecorder();
            record.setEnabled(true);
            record.setText("录制 / 更新告警录音");
        }
    }

    private void releaseRecorder() {
        if (recorder!=null) {
            try { recorder.reset(); } catch (RuntimeException ignored) {}
            recorder.release();
            recorder=null;
        }
    }

    @Override public void onRequestPermissionsResult(int requestCode,String[] permissions,int[] results) {
        super.onRequestPermissionsResult(requestCode,permissions,results);
        if (requestCode==REQUEST_AUDIO && results.length>0 && results[0]==PackageManager.PERMISSION_GRANTED)
            record();
        else if (requestCode==REQUEST_AUDIO)
            Toast.makeText(this,"未授予麦克风权限，无法录制告警声音",Toast.LENGTH_LONG).show();
    }

    @Override protected void onResume() {
        super.onResume();
        ui.post(update);
    }

    @Override protected void onPause() {
        ui.removeCallbacks(update);
        super.onPause();
    }

    @Override protected void onDestroy() {
        ui.removeCallbacksAndMessages(null);
        releaseRecorder();
        super.onDestroy();
    }
}
