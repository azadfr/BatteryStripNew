package cn.wirelesstray.mobile;
import android.content.Context;
import java.util.ArrayDeque;
final class DebugLog {
 private static final ArrayDeque<String> lines=new ArrayDeque<>();
 static synchronized void add(Context c,String s){if(!c.getSharedPreferences("settings",0).getBoolean("debug",false))return;String line=new java.text.SimpleDateFormat("HH:mm:ss.SSS",java.util.Locale.ROOT).format(new java.util.Date())+" "+s;lines.addLast(line);while(lines.size()>2000)lines.removeFirst();android.util.Log.d("WirelessTrayDebug",line);}
 static synchronized String snapshot(){return lines.isEmpty()?"暂无日志，请开启 Debug 并运行同步。":String.join("\n",lines);}
}
