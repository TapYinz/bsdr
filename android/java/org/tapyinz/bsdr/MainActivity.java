package org.tapyinz.bsdr;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Color;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowManager;
import android.widget.LinearLayout;
import android.widget.Toast;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity {
 private TerminalView terminal;
 private final ExecutorService sessions=Executors.newSingleThreadExecutor();
 private UsbManager usb;
 private UsbDeviceConnection connection;
 private UsbDevice selected;
 private volatile boolean changing=false,destroyed=false,usbMode=false;
 private Thread reader;
 private boolean silentReplay;
 private long lastCapture=0;
 private static final String PERMISSION="org.tapyinz.bsdr.USB_PERMISSION";
 private final BroadcastReceiver devices=new BroadcastReceiver(){@Override public void onReceive(Context context,Intent intent){
  if(PERMISSION.equals(intent.getAction())){UsbDevice device=intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);if(intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED,false)&&device!=null)connect(device);else message("USB permission was denied. Demo remains available.");}
  else if(UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())){UsbDevice device=intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);if(selected!=null&&device!=null&&device.getDeviceId()==selected.getDeviceId()){message("RTL-SDR disconnected; stopping receiver.");switchSession(true,null);}}
 }};
 private void previewOrientation(Intent intent){if(!getPackageName().endsWith(".preview"))return;String mode=intent.getStringExtra("test_orientation");if("portrait".equals(mode))setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);else if("landscape".equals(mode))setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);}
 @Override protected void onNewIntent(Intent intent){super.onNewIntent(intent);previewOrientation(intent);}
 @Override public void onCreate(Bundle state){super.onCreate(state);previewOrientation(getIntent());
  getWindow().setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN,WindowManager.LayoutParams.FLAG_FULLSCREEN);getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE|WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN);
  usb=(UsbManager)getSystemService(USB_SERVICE);silentReplay=getIntent().getBooleanExtra("test_replay",false);
  LinearLayout outer=new LinearLayout(this);outer.setOrientation(LinearLayout.VERTICAL);outer.setBackgroundColor(Color.rgb(12,16,21));
  terminal=new TerminalView(this);outer.addView(terminal,new LinearLayout.LayoutParams(-1,0,1));
  terminal.setInputAction(this::showInputs);
  setContentView(outer);terminal.requestFocus();
  if(getIntent().getBooleanExtra("test_icon",false))try{IconCheck.export(this);}catch(Exception e){android.util.Log.e("BSDR","Icon check failed",e);}
  IntentFilter filter=new IntentFilter(PERMISSION);filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
  if(Build.VERSION.SDK_INT>=33)registerReceiver(devices,filter,Context.RECEIVER_NOT_EXPORTED);else registerReceiver(devices,filter);
  try{copyAssets("profiles",new File(getFilesDir(),"share/bsdr/profiles"));copyAssets("licenses",new File(getFilesDir(),"licenses"));copyAssets("demo",new File(getFilesDir(),"demo/share/bsdr/profiles"));
   File demoConfig=new File(getFilesDir(),"demo/config/bsdr");demoConfig.mkdirs();File settings=new File(demoConfig,"settings.tsv");if(!settings.exists())try(FileOutputStream seed=new FileOutputStream(settings)){seed.write("Profile\tDemo Regional Dispatch\n".getBytes(StandardCharsets.UTF_8));}}catch(Exception e){message("Could not install bundled profiles: "+e.getMessage());}
  switchSession(!silentReplay,null);
 }
 private void message(String text){runOnUiThread(()->Toast.makeText(this,text,Toast.LENGTH_LONG).show());}
 private void copyAssets(String name,File destination)throws Exception{destination.mkdirs();for(String entry:getAssets().list(name)){File out=new File(destination,entry);if(out.exists())continue;try(InputStream in=getAssets().open(name+"/"+entry);FileOutputStream stream=new FileOutputStream(out)){byte[] bytes=new byte[16384];int n;while((n=in.read(bytes))>0)stream.write(bytes,0,n);}}}
 private boolean supported(UsbDevice d){for(int[] pair:RtlIds.PAIRS)if(pair[0]==d.getVendorId()&&pair[1]==d.getProductId())return true;return false;}
 private void showInputs(){
  java.util.ArrayList<UsbDevice> list=new java.util.ArrayList<>(usb.getDeviceList().values());
  list.sort((a,b)->a.getDeviceName().compareTo(b.getDeviceName()));
  java.util.ArrayList<String> labels=new java.util.ArrayList<>();labels.add("Rec");labels.add("Demo / simulated source"+(!usbMode?" / active":""));
  for(UsbDevice d:list){String name=d.getProductName();if(name==null||name.trim().isEmpty())name="USB device";labels.add((supported(d)?"RTL-SDR / ":"Unsupported / ")+name+String.format(java.util.Locale.ROOT," [%04X:%04X]",d.getVendorId(),d.getProductId()));}
  int refresh=labels.size();labels.add("Refresh devices");labels.add("Cancel");
  terminal.showPanelMenu("Input sources",labels.toArray(new String[0]),item->{if(item==1){if(usbMode)switchSession(true,null);}else if(item==refresh)showInputs();else if(item>=2&&item<refresh){UsbDevice d=list.get(item-2);if(supported(d))permission(d);else message("This USB device is not supported by the RTL-SDR receiver.");}});
 }
 private void permission(UsbDevice device){if(usb.hasPermission(device))connect(device);else usb.requestPermission(device,PendingIntent.getBroadcast(this,0,new Intent(PERMISSION).setPackage(getPackageName()),PendingIntent.FLAG_UPDATE_CURRENT|(Build.VERSION.SDK_INT>=31?PendingIntent.FLAG_MUTABLE:0)));}
 private void connect(UsbDevice device){switchSession(false,device);}
 private void switchSession(boolean demo,UsbDevice device){
  if(changing||destroyed)return;changing=true;
  sessions.execute(()->{
   try{
    Native.stop();if(getIntent().getBooleanExtra("core_selftest",false)){int test=Native.selfTest();android.util.Log.i("BSDR","Native core self-test result="+test);try(FileOutputStream report=new FileOutputStream(new File(getFilesDir(),"core-selftest.txt"))){report.write(("result="+test+"\n").getBytes(StandardCharsets.UTF_8));}}
    if(reader!=null){reader.join(1000);reader=null;}if(connection!=null){connection.close();connection=null;}selected=null;
    int fd=silentReplay?-2:-1;if(!demo&&!silentReplay){connection=usb.openDevice(device);if(connection==null)throw new IllegalStateException("USB device could not be opened");fd=connection.getFileDescriptor();selected=device;}
    final boolean mode=demo;final int descriptor=fd;
    java.util.concurrent.CountDownLatch ready=new java.util.concurrent.CountDownLatch(1);
    runOnUiThread(()->{terminal.reset();terminal.resizeNative();ready.countDown();});ready.await();
    File sessionHome=silentReplay?new File(getFilesDir(),"verification"):demo?new File(getFilesDir(),"demo"):getFilesDir();
    if(silentReplay){copyAssets("fixtures",new File(sessionHome,"fixtures"));try(FileOutputStream f=new FileOutputStream(new File(sessionHome,"fixtures/fixture.ini"))){f.write("[profile]\nversion = 1\nname = Recorded IQ verification\nsystem = Fixture\nprotocol = P25\ncategory = Public Safety\n\n[site Recorded voice]\ncontrols = 851.3750\nstart_mhz = 851.3750\n".getBytes(StandardCharsets.UTF_8));}File cfg=new File(sessionHome,"config/bsdr");cfg.mkdirs();try(FileOutputStream f=new FileOutputStream(new File(cfg,"settings.tsv"))){f.write("Volume\t0\n".getBytes(StandardCharsets.UTF_8));}try(FileOutputStream f=new FileOutputStream(new File(cfg,"aliases.tsv"))){f.write("10384\tRecorded fixture voice\n".getBytes(StandardCharsets.UTF_8));}try(FileOutputStream f=new FileOutputStream(new File(cfg,"aliases.tsv.listening.tsv"))){f.write("0\t0\n10384\t1\n".getBytes(StandardCharsets.UTF_8));}}
    Native.start(sessionHome.getAbsolutePath(),mode,descriptor);usbMode=!demo;runOnUiThread(()->terminal.resizeNative());
    reader=new Thread(()->{try{InputStream stream=new InputStream(){byte[] pending=new byte[0];int cursor;
      @Override public int read(){byte[] one=new byte[1];return read(one,0,1)<0?-1:one[0]&255;}
      @Override public int read(byte[] data,int offset,int count){if(count==0)return 0;while(cursor>=pending.length){pending=Native.read();cursor=0;if(pending==null)return -1;}int n=Math.min(pending.length-cursor,count);System.arraycopy(pending,cursor,data,offset,n);cursor+=n;return n;}
     };InputStreamReader decoded=new InputStreamReader(stream,StandardCharsets.UTF_8);char[] chars=new char[8192];int n;while((n=decoded.read(chars))>=0){if(n>0){terminal.feed(chars,n);if(getIntent().getBooleanExtra("test_capture",false)&&System.currentTimeMillis()-lastCapture>500){lastCapture=System.currentTimeMillis();try(FileOutputStream capture=new FileOutputStream(new File(getFilesDir(),"screen.txt"))){capture.write(terminal.snapshot().getBytes(StandardCharsets.UTF_8));try(FileOutputStream uiState=new FileOutputStream(new File(getFilesDir(),"ui-state.json"))){uiState.write(terminal.debugState().getBytes(StandardCharsets.UTF_8));}}}}}}catch(Exception ignored){}if(!changing&&!destroyed)runOnUiThread(()->{if(!changing&&!destroyed)finish();});},"BSDR screen");reader.start();
    message(silentReplay?"Silent recorded-IQ verification — Volume 0":demo?"Demo input — simulated data":"USB ready. Select a profile, then tap Space to start.");
   }catch(Throwable e){message("BSDR could not start: "+e.getMessage());}
   finally{changing=false;}
  });
 }
 @Override public void onBackPressed(){if(terminal.dismissPanelMenu())return;String text=terminal.snapshot();if(text.contains("1 Settings")||text.contains("1 Profiles")||text.contains("1 Profile Setup")||text.contains("EDIT ")||text.contains("PROFILE SETUP /")||text.contains("SYSTEM EDIT /")||text.contains("MANUAL LISTENING PROFILES")||text.contains("WHO YOU MAY HEAR")||text.contains("F9 / Esc Back")){terminal.send("\033");return;}new AlertDialog.Builder(this).setTitle("Close BSDR").setMessage("Stop reception and close BSDR?").setNegativeButton("Cancel",null).setPositiveButton("Close",(dialog,which)->finish()).show();}
 @Override protected void onPause(){terminal.cancelRecordingHold();super.onPause();}
 @Override protected void onDestroy(){destroyed=true;unregisterReceiver(devices);sessions.execute(()->{Native.stop();if(connection!=null)connection.close();});sessions.shutdown();super.onDestroy();}
}
