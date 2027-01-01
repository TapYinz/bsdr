package org.tapyinz.bsdr;

import android.app.Activity;
import android.widget.FrameLayout;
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
import android.view.KeyEvent;
import android.view.WindowManager;


import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends Activity {
 TerminalView terminal;
 private FrameLayout outer;
 private View replay;
 void showReplay(View content){
  replay=content;
  content.setClickable(true);
  outer.addView(content,new FrameLayout.LayoutParams(-1,-1));
  terminal.setReplayDismiss(()->player.close());
  placeReplay();
 }
 private void placeReplay(){
  if(replay==null)return;
  FrameLayout.LayoutParams params=(FrameLayout.LayoutParams)replay.getLayoutParams();
  int top=terminal.panelTop();
  if(params.topMargin!=top){params.topMargin=top;replay.setLayoutParams(params);}
 }
 void hideReplay(){
  terminal.setReplayDismiss(null);
  outer.removeView(replay);replay=null;player=null;terminal.requestFocus();
 }
 @Override public boolean dispatchKeyEvent(KeyEvent event){
  if(player==null)return super.dispatchKeyEvent(event);
  int code=event.getKeyCode();
  if(code==KeyEvent.KEYCODE_BACK || code==KeyEvent.KEYCODE_ESCAPE ||
     code==KeyEvent.KEYCODE_ENTER || code==KeyEvent.KEYCODE_NUMPAD_ENTER || code==KeyEvent.KEYCODE_DPAD_CENTER){
   if(event.getAction()==KeyEvent.ACTION_UP && !event.isCanceled()){
    if(code==KeyEvent.KEYCODE_BACK || code==KeyEvent.KEYCODE_ESCAPE)player.close();
    else player.toggle();
   }
   return true;
  }
  if(terminal.hasFocus() && !event.isSystem())return true;
  return super.dispatchKeyEvent(event);
 }
 float playingZoom(){return terminal.playingZoom();}
 SessionPlayer player;
 private File pendingExport;
 void exportRecording(File file){
  pendingExport=file;
  Intent intent=new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
    .setType("application/zip").putExtra(Intent.EXTRA_TITLE,file.getName().replace(".bsdr",".zip"));
  try{startActivityForResult(intent,49);}
  catch(android.content.ActivityNotFoundException e){message("No file picker available");}
 }
 @Override protected void onActivityResult(int request,int result,Intent data){
  super.onActivityResult(request,result,data);
  if(request!=49 || pendingExport==null)return;
  File file=pendingExport;pendingExport=null;
  if(result!=RESULT_OK || data==null || data.getData()==null)return;
  new Thread(()->{
   try{
    try(java.util.zip.ZipOutputStream zip=new java.util.zip.ZipOutputStream(getContentResolver().openOutputStream(data.getData()))){
     byte[] block=new byte[65536];
     for(File part:new File[]{file,SessionPlayer.wav(file)}){
      zip.putNextEntry(new java.util.zip.ZipEntry(part.getName()));
      try(InputStream input=new java.io.FileInputStream(part)){
       for(int n;(n=input.read(block))!=-1;)zip.write(block,0,n);
      }
      zip.closeEntry();
     }
    }
    message("Exported audio and BSDR timeline");
   }catch(Exception e){message("Export failed: "+e.getMessage());}
  },"bsdr-export").start();
 }
 private final ExecutorService sessions=Executors.newSingleThreadExecutor();
 private UsbManager usb;
 private UsbDeviceConnection connection;
 private UsbDevice selected;
 private volatile boolean changing=false,destroyed=false;
 private Thread reader;
 private boolean silentReplay;
 private long lastCapture=0;
 private static final String PERMISSION="org.tapyinz.bsdr.USB_PERMISSION";
 private final BroadcastReceiver devices=new BroadcastReceiver(){@Override public void onReceive(Context context,Intent intent){
  if(PERMISSION.equals(intent.getAction())){UsbDevice device=intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);if(intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED,false)&&device!=null)connect(device);else message("USB permission was denied. Select an input to retry.");}
  else if(UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())){UsbDevice device=intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);if(selected!=null&&device!=null&&device.getDeviceId()==selected.getDeviceId()){message("RTL-SDR disconnected; stopping receiver.");switchSession(null);}}
 }};
 private void previewOrientation(Intent intent){if(!getPackageName().endsWith(".preview"))return;String mode=intent.getStringExtra("test_orientation");if("portrait".equals(mode))setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);else if("landscape".equals(mode))setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);}
 @Override protected void onNewIntent(Intent intent){super.onNewIntent(intent);previewOrientation(intent);}
 @Override public void onCreate(Bundle state){super.onCreate(state);previewOrientation(getIntent());
  getWindow().setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN,WindowManager.LayoutParams.FLAG_FULLSCREEN);getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE|WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_HIDDEN);
  usb=(UsbManager)getSystemService(USB_SERVICE);silentReplay=getPackageName().endsWith(".preview")&&getIntent().getBooleanExtra("test_replay",false);
  outer=new FrameLayout(this);outer.setBackgroundColor(Color.rgb(12,16,21));
  terminal=new TerminalView(this);terminal.tuner=new SingleTuner(this,terminal);
  terminal.previewKeyboard=getPackageName().endsWith(".preview")&&getIntent().getBooleanExtra("test_keyboard",false);
  outer.addView(terminal,new FrameLayout.LayoutParams(-1,-1));
  terminal.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->placeReplay());
  terminal.setInputAction(this::showInputs);
  setContentView(outer);terminal.requestFocus();
  if(getPackageName().endsWith(".preview")&&getIntent().getBooleanExtra("test_icon",false))try{IconCheck.export(this);}catch(Exception e){android.util.Log.e("BSDR","Icon check failed",e);}
  IntentFilter filter=new IntentFilter(PERMISSION);filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
  if(Build.VERSION.SDK_INT>=33)registerReceiver(devices,filter,Context.RECEIVER_NOT_EXPORTED);else registerReceiver(devices,filter);
  try{copyAssets("profiles",new File(getFilesDir(),"share/bsdr/profiles"));copyAssets("licenses",new File(getFilesDir(),"licenses"));copyAssets("demo",new File(getFilesDir(),"demo/share/bsdr/profiles"));
  }catch(Exception e){message("Could not install bundled profiles: "+e.getMessage());}
  switchSession(null);
 }
 void message(String text){runOnUiThread(()->terminal.notice(text));}
 private void copyAssets(String name,File destination)throws Exception{destination.mkdirs();for(String entry:getAssets().list(name)){File out=new File(destination,entry);if(out.exists())continue;try(InputStream in=getAssets().open(name+"/"+entry);FileOutputStream stream=new FileOutputStream(out)){byte[] bytes=new byte[16384];int n;while((n=in.read(bytes))>0)stream.write(bytes,0,n);}}}
 private boolean savingUsbAccess;
 private static boolean rootUnavailable;
 private void selectReceiver(UsbDevice device){
  if(savingUsbAccess){message("USB request pending");return;}
  // The normal Android permission path already connects immediately for existing grants.
  if(usb.hasPermission(device) || rootUnavailable || !"org.tapyinz.bsdr".equals(getPackageName())){
   permission(device);
   return;
  }
  savingUsbAccess=true;
  new Thread(()->{
   boolean saved=UsbRoot.save(this,device);
   runOnUiThread(()->{
    savingUsbAccess=false;
    if(destroyed)return;
    UsbDevice current=usb.getDeviceList().get(device.getDeviceName());
    if(current==null || current.getDeviceId()!=device.getDeviceId() ||
       current.getVendorId()!=device.getVendorId() || current.getProductId()!=device.getProductId()){
     message("Receiver changed. Reopen Input.");
     return;
    }
    // Avoid repeating a declined root request during this app session.
    if(!saved)rootUnavailable=true;
    permission(current);
   });
  },"bsdr-usb-access").start();
 }
 private void showInputs(){
  if(savingUsbAccess){message("USB request pending");return;}
  java.util.ArrayList<UsbDevice> list=new java.util.ArrayList<>(usb.getDeviceList().values());
  list.sort((a,b)->a.getDeviceName().compareTo(b.getDeviceName()));
  java.util.ArrayList<String> labels=new java.util.ArrayList<>();labels.add("Playback");labels.add(terminal.tuner.mode==0?"Single":"Trunk");
  for(UsbDevice d:list){String name=d.getProductName();if(name==null||name.trim().isEmpty())name="USB device";labels.add((UsbRoot.supported(d)?"RTL-SDR / ":"Unsupported / ")+name+String.format(java.util.Locale.ROOT," [%04X:%04X]",d.getVendorId(),d.getProductId())+(selected!=null&&selected.getDeviceId()==d.getDeviceId()?" / active":""));}
  terminal.showPanelMenu("Input sources",labels.toArray(new String[0]),item->{
   if(item==0){if(terminal.canPlay())SessionPlayer.choose(this);else message("Stop recording and reception before playback.");}
   else if(item==1)terminal.tuner.toggle();
   else if(item>=2 && item-2<list.size()){
    UsbDevice device=list.get(item-2);
    if(UsbRoot.supported(device))selectReceiver(device);
    else message("This USB device is not supported by the RTL-SDR receiver.");
   }
  });
 }
 private void permission(UsbDevice device){if(usb.hasPermission(device))connect(device);else usb.requestPermission(device,PendingIntent.getBroadcast(this,0,new Intent(PERMISSION).setPackage(getPackageName()),PendingIntent.FLAG_UPDATE_CURRENT|(Build.VERSION.SDK_INT>=31?PendingIntent.FLAG_MUTABLE:0)));}
 private void connect(UsbDevice device){switchSession(device);}
 boolean canChangeMode(){return !changing&&!destroyed&&!silentReplay;}
 void restartMode(){switchSession(selected);}
 private void switchSession(UsbDevice device){
  if(changing||destroyed)return;changing=true;
  sessions.execute(()->{
   try{
    Native.stop();if(getPackageName().endsWith(".preview")&&getIntent().getBooleanExtra("core_selftest",false)){int test=Native.selfTest();android.util.Log.i("BSDR","Native core self-test result="+test);try(FileOutputStream report=new FileOutputStream(new File(getFilesDir(),"core-selftest.txt"))){report.write(("result="+test+"\n").getBytes(StandardCharsets.UTF_8));}}
    if(reader!=null){reader.join(1000);reader=null;}if(connection!=null){connection.close();connection=null;}selected=null;
    int fd=silentReplay?-2:-1;if(device!=null&&!silentReplay){connection=usb.openDevice(device);if(connection==null)throw new IllegalStateException("USB device could not be opened");fd=connection.getFileDescriptor();selected=device;}
    final int descriptor=fd;
    java.util.concurrent.CountDownLatch ready=new java.util.concurrent.CountDownLatch(1);
    runOnUiThread(()->{terminal.reset();terminal.tuner.offline=descriptor==-1;terminal.resizeNative();ready.countDown();});ready.await();
    File sessionHome=silentReplay?new File(getFilesDir(),"verification"):getFilesDir();
    if(silentReplay){copyAssets("fixtures",new File(sessionHome,"fixtures"));try(FileOutputStream f=new FileOutputStream(new File(sessionHome,"fixtures/fixture.ini"))){f.write("[profile]\nversion = 1\nname = Recorded IQ verification\nsystem = Fixture\nprotocol = P25\ncategory = Public Safety\n\n[site Recorded voice]\ncontrols = 851.3750\nstart_mhz = 851.3750\n".getBytes(StandardCharsets.UTF_8));}File cfg=new File(sessionHome,"config/bsdr");cfg.mkdirs();try(FileOutputStream f=new FileOutputStream(new File(cfg,"settings.tsv"))){f.write("Volume\t0\n".getBytes(StandardCharsets.UTF_8));}try(FileOutputStream f=new FileOutputStream(new File(cfg,"aliases.tsv"))){f.write("10384\tRecorded fixture voice\n".getBytes(StandardCharsets.UTF_8));}try(FileOutputStream f=new FileOutputStream(new File(cfg,"aliases.tsv.listening.tsv"))){f.write("0\t0\n10384\t1\n".getBytes(StandardCharsets.UTF_8));}}
    Native.start(sessionHome.getAbsolutePath(),descriptor,terminal.tuner.mode,terminal.tuner.hz);runOnUiThread(()->terminal.resizeNative());
    reader=new Thread(()->{try{InputStream stream=new InputStream(){byte[] pending=new byte[0];int cursor;
      @Override public int read(){byte[] one=new byte[1];return read(one,0,1)<0?-1:one[0]&255;}
      @Override public int read(byte[] data,int offset,int count){if(count==0)return 0;while(cursor>=pending.length){pending=Native.read();cursor=0;if(pending==null)return -1;}int n=Math.min(pending.length-cursor,count);System.arraycopy(pending,cursor,data,offset,n);cursor+=n;return n;}
     };InputStreamReader decoded=new InputStreamReader(stream,StandardCharsets.UTF_8);char[] chars=new char[8192];int n;while((n=decoded.read(chars))>=0){if(n>0){terminal.feed(chars,n);if(getPackageName().endsWith(".preview")&&getIntent().getBooleanExtra("test_capture",false)&&System.currentTimeMillis()-lastCapture>500){lastCapture=System.currentTimeMillis();try(FileOutputStream capture=new FileOutputStream(new File(getFilesDir(),"screen.txt"))){capture.write(terminal.snapshot().getBytes(StandardCharsets.UTF_8));try(FileOutputStream uiState=new FileOutputStream(new File(getFilesDir(),"ui-state.json"))){uiState.write(terminal.debugState().getBytes(StandardCharsets.UTF_8));}}}}}}catch(Exception ignored){}if(!changing&&!destroyed)runOnUiThread(()->{if(!changing&&!destroyed)finish();});},"BSDR screen");reader.start();
    if(silentReplay)message("Silent recorded-IQ verification");
    else if(device!=null)message(terminal.tuner.mode!=0?"USB ready. Tap Enter Start to listen.":"USB ready. Select a profile, then press Enter to start.");
   }catch(Throwable e){message("BSDR could not start: "+e.getMessage());}
   finally{changing=false;}
  });
 }
 @Override public void onBackPressed(){if(player!=null){player.close();return;}if(terminal.closeChoices()||terminal.dismissPanelMenu())return;String text=terminal.snapshot();if(terminal.editingField()||text.contains("2 Profiles")||text.contains("2 Sites")||text.contains("2 Settings")||text.contains("1 Profiles")||text.contains("1 Profile Setup")||text.contains("EDIT ")||text.contains("PROFILE SETUP /")||text.contains("SYSTEM EDIT /")||text.contains("MANUAL LISTENING PROFILES")||text.contains("WHO YOU MAY HEAR")||text.contains("F9 / Esc Back")){terminal.send("\033");return;}terminal.list("Close BSDR?",new String[]{"Cancel","Stop reception and close BSDR"},0,i->{if(i==1)finish();});}
 @Override protected void onPause(){if(player!=null)player.pause();terminal.cancelRecordingHold();super.onPause();}
 @Override protected void onDestroy(){destroyed=true;if(player!=null)player.release();unregisterReceiver(devices);sessions.execute(()->{Native.stop();if(connection!=null)connection.close();});sessions.shutdown();super.onDestroy();}
}
