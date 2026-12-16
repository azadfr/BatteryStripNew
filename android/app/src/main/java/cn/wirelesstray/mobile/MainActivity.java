package cn.wirelesstray.mobile;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.method.PasswordTransformationMethod;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;

public final class MainActivity extends Activity {
    private final Handler ui = new Handler(Looper.getMainLooper());
    private TextView status;
    private Button start, stop;
    private final Runnable update = new Runnable() {
        @Override public void run() {
            String text=SyncService.status;
            if (!status.getText().toString().equals(text)) status.setText(text);
            start.setText(SyncService.running?"保存并立即同步":"开始同步");
            stop.setEnabled(SyncService.running);
            ui.postDelayed(this,1000);
        }
    };
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.main);
        if (Build.VERSION.SDK_INT>=35) {
            View root=findViewById(R.id.root);
            root.setOnApplyWindowInsetsListener((v,insets)->{
                android.graphics.Insets edges=insets.getInsets(WindowInsets.Type.systemBars() |
                    WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
                v.setPadding(edges.left,edges.top,edges.right,edges.bottom);
                return insets;
            });
            root.requestApplyInsets();
        }
        SharedPreferences prefs=getSharedPreferences("settings",MODE_PRIVATE);
        EditText host=findViewById(R.id.host), code=findViewById(R.id.code);
        host.setText(prefs.getString("host",""));
        code.setText(prefs.getString("code",""));
        CheckBox show=findViewById(R.id.show);
        show.setOnCheckedChangeListener((button,on)->{
            code.setTransformationMethod(on?null:PasswordTransformationMethod.getInstance());
            code.setSelection(code.length());
        });
        status=findViewById(R.id.status);
        start=findViewById(R.id.start);
        stop=findViewById(R.id.stop);
        start.setOnClickListener(v->{
            String address=host.getText().toString().trim(), secret=code.getText().toString().trim();
            try {
                new Protocol(address,secret);
                prefs.edit().putString("host",address).putString("code",secret).apply();
                startForegroundService(new Intent(this,SyncService.class));
                if (Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)
                    !=PackageManager.PERMISSION_GRANTED)
                    requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},1);
            } catch (IllegalArgumentException e) {
                Toast.makeText(this,e.getMessage(),Toast.LENGTH_LONG).show();
            } catch (RuntimeException e) {
                Toast.makeText(this,"无法启动同步，请检查系统的后台运行限制",Toast.LENGTH_LONG).show();
            }
        });
        stop.setOnClickListener(v->stopService(new Intent(this,SyncService.class)));
    }
    @Override protected void onResume() {super.onResume();ui.post(update);}
    @Override protected void onPause() {ui.removeCallbacks(update);super.onPause();}
}
