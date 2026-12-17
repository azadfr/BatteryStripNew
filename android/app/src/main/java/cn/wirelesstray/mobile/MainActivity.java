package cn.wirelesstray.mobile;
import android.Manifest; import android.app.Activity; import android.content.*; import android.content.pm.PackageManager;
import android.media.MediaRecorder; import android.os.*; import android.text.method.PasswordTransformationMethod; import android.view.*; import android.widget.*; import java.io.File;
public final class MainActivity extends Activity {
 private final Handler ui=new Handler(Looper.getMainLooper()); private TextView status; private LinearLayout deviceSettings; private Button start,stop,record; private EditText interval,yellow,red; private CheckBox sound,notify; private MediaRecorder recorder; private File recording;
 private final Runnable update=new Runnable(){ public void run(){status.setText(SyncService.status); refreshDeviceSettings(); start.setText(SyncService.running?"保存并立即同步":"开始同步"); stop.setEnabled(SyncService.running); ui.postDelayed(this,1000); }};
 private void refreshDeviceSettings(){
  SharedPreferences p=getSharedPreferences("settings",MODE_PRIVATE);
  for(long i:SyncService.deviceLevels.keySet()){
   String label=SyncService.deviceName(i)+"  "+(SyncService.deviceLevels.get(i)<0?"离线":SyncService.deviceLevels.get(i)+"%")+"  播放录音";
   CheckBox existing=deviceSettings.findViewWithTag(i);
   if(existing!=null){existing.setText(label);continue;}
   final long index=i;
   CheckBox row=new CheckBox(this); row.setTag(index); row.setText(label); row.setChecked(p.getBoolean("sound_"+index,p.getBoolean("sound",false)));
   row.setOnCheckedChangeListener((b,on)->p.edit().putBoolean("sound_"+index,on).apply()); deviceSettings.addView(row);
   CheckBox notice=new CheckBox(this); notice.setTag("n"+index); notice.setText(SyncService.deviceName(index)+"  弹出阈值通知"); notice.setChecked(p.getBoolean("notify_"+index,p.getBoolean("notify",true)));
   notice.setOnCheckedChangeListener((b,on)->p.edit().putBoolean("notify_"+index,on).apply()); deviceSettings.addView(notice);
  }
 }
 private int value(EditText e,int d,int min,int max){try{int n=Integer.parseInt(e.getText().toString());return n>=min&&n<=max?n:d;}catch(RuntimeException x){return d;}}
 private void save(SharedPreferences p){p.edit().putInt("interval",value(interval,120,1,86400)).putInt("yellow",value(yellow,30,1,100)).putInt("red",value(red,15,0,99)).putBoolean("sound",sound.isChecked()).putBoolean("notify",notify.isChecked()).apply();}
 @Override protected void onCreate(Bundle state){super.onCreate(state);setContentView(R.layout.main); View root=findViewById(R.id.root); if(Build.VERSION.SDK_INT>=35){root.setOnApplyWindowInsetsListener((v,i)->{android.graphics.Insets e=i.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout()|WindowInsets.Type.ime());v.setPadding(e.left,e.top,e.right,e.bottom);return i;});root.requestApplyInsets();}
  SharedPreferences p=getSharedPreferences("settings",MODE_PRIVATE); EditText host=findViewById(R.id.host),code=findViewById(R.id.code); interval=findViewById(R.id.interval);yellow=findViewById(R.id.yellow);red=findViewById(R.id.red); sound=findViewById(R.id.sound);notify=findViewById(R.id.notify);deviceSettings=findViewById(R.id.deviceSettings);
  interval.setText(""+p.getInt("interval",120));yellow.setText(""+p.getInt("yellow",30));red.setText(""+p.getInt("red",15));sound.setChecked(p.getBoolean("sound",false));notify.setChecked(p.getBoolean("notify",true));host.setText(p.getString("host",""));code.setText(p.getString("code",""));
  CheckBox show=findViewById(R.id.show);show.setOnCheckedChangeListener((b,on)->{code.setTransformationMethod(on?null:PasswordTransformationMethod.getInstance());code.setSelection(code.length());}); status=findViewById(R.id.status);start=findViewById(R.id.start);stop=findViewById(R.id.stop);record=findViewById(R.id.record);
  start.setOnClickListener(v->{String a=host.getText().toString().trim(),c=code.getText().toString().trim();try{new Protocol(a,c);save(p);p.edit().putString("host",a).putString("code",c).apply();startForegroundService(new Intent(this,SyncService.class));if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},1);}catch(IllegalArgumentException e){Toast.makeText(this,e.getMessage(),Toast.LENGTH_LONG).show();}catch(RuntimeException e){Toast.makeText(this,"无法启动同步，请检查系统的后台运行限制",Toast.LENGTH_LONG).show();}}); stop.setOnClickListener(v->stopService(new Intent(this,SyncService.class))); record.setOnClickListener(v->record());
 }
 private void record(){if(recorder!=null)return;if(Build.VERSION.SDK_INT>=23&&checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED){requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO},2);return;}try{recording=new File(getFilesDir(),"battery-alert.m4a");recorder=new MediaRecorder(this);recorder.setAudioSource(MediaRecorder.AudioSource.MIC);recorder.setOutputFormat(MediaRecorder.OutputFormat.MPEG_4);recorder.setAudioEncoder(MediaRecorder.AudioEncoder.AAC);recorder.setOutputFile(recording.getAbsolutePath());recorder.prepare();recorder.start();record.setText("录音中…（5 秒后保存）");ui.postDelayed(()->{if(recorder!=null){boolean ok=true;try{recorder.stop();}catch(RuntimeException ignored){ok=false;}recorder.release();recorder=null;record.setText("录制 / 更新告警录音");if(!ok){Toast.makeText(this,"录音失败",Toast.LENGTH_SHORT).show();return;}getSharedPreferences("settings",MODE_PRIVATE).edit().putString("recording",recording.toURI().toString()).putBoolean("sound",true).apply();record.setText("录制 / 更新告警录音");Toast.makeText(this,"告警录音已保存",Toast.LENGTH_SHORT).show();}},5000);}catch(Exception e){if(recorder!=null)recorder.release();recorder=null;Toast.makeText(this,"无法录音，请检查麦克风权限",Toast.LENGTH_LONG).show();}}
 @Override protected void onResume(){super.onResume();ui.post(update);}@Override protected void onPause(){ui.removeCallbacks(update);super.onPause();}
}
