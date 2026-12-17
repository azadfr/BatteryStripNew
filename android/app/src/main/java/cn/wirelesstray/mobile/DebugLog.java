package cn.wirelesstray.mobile;
import android.content.Context;
import java.io.*;
import java.nio.charset.StandardCharsets;
final class DebugLog {
 private static File file(Context c){return new File(c.getFilesDir(),"debug.log");}
 static synchronized void add(Context c,String s){
  if(!c.getSharedPreferences("settings",0).getBoolean("debug",false))return;
  String line=new java.text.SimpleDateFormat("HH:mm:ss.SSS",java.util.Locale.ROOT).format(new java.util.Date())+" "+s;
  android.util.Log.d("WirelessTrayDebug",line);
  try {File f=file(c);if(f.length()>32*1024){File old=new File(c.getFilesDir(),"debug.previous.log");if(old.exists())old.delete();if(!f.renameTo(old))return;}try(FileOutputStream out=new FileOutputStream(f,true)){out.write((line+"\n").getBytes(StandardCharsets.UTF_8));}}catch(IOException e){android.util.Log.e("WirelessTrayDebug","log write",e);}
 }
 static synchronized String snapshot(Context c){StringBuilder b=new StringBuilder();for(File f:new File[]{new File(c.getFilesDir(),"debug.previous.log"),file(c)}){if(!f.isFile())continue;try(BufferedReader r=new BufferedReader(new InputStreamReader(new FileInputStream(f),StandardCharsets.UTF_8))){String line;while((line=r.readLine())!=null)b.append(line).append('\n');}catch(IOException e){b.append("log read error\n");}}String[] lines=b.toString().split("\n"); if(lines.length>250){b.setLength(0);for(int i=lines.length-250;i<lines.length;i++)b.append(lines[i]).append('\n');}return b.length()==0?"暂无日志，请开启 Debug 并运行同步。":b.toString();}
}
