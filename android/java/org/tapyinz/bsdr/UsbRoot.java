package org.tapyinz.bsdr;

import android.hardware.usb.UsbDevice;
import android.os.Bundle;
import android.os.IBinder;
import android.os.UserHandle;
import java.util.concurrent.TimeUnit;

/** One-shot USB administrator for a selected receiver missing Android permission. */
public final class UsbRoot {
 static boolean supported(UsbDevice device){
  for(int[] pair:RtlIds.PAIRS)
   if(pair[0]==device.getVendorId() && pair[1]==device.getProductId())return true;
  return false;
 }

 static boolean save(android.content.Context context,UsbDevice device){
  if(!supported(device) || !"org.tapyinz.bsdr".equals(context.getPackageName()))return false;
  String apk=context.getPackageCodePath();
  if(!apk.startsWith("/data/app/") || apk.contains("'"))return false;
  // Only the installed APK path and integers enter the command. Never use USB strings.
  String command="CLASSPATH='"+apk+"' /system/bin/app_process /system/bin org.tapyinz.bsdr.UsbRoot "
    +android.os.Process.myUid()+" "+device.getDeviceId()+" "+device.getVendorId()+" "+device.getProductId();
  Process process=null;
  try{
   process=new ProcessBuilder("su","-c",command).redirectErrorStream(true).start();
   return process.waitFor(60,TimeUnit.SECONDS) && process.exitValue()==0;
  }catch(InterruptedException e){
   Thread.currentThread().interrupt();
   return false;
  }catch(java.io.IOException|SecurityException e){
   return false;
  }finally{
   if(process!=null && process.isAlive())process.destroy();
  }
 }

 private static Object service(String name,Class<?> api)throws Exception{
  Object binder=Class.forName("android.os.ServiceManager").getMethod("getService",String.class).invoke(null,name);
  return Class.forName(api.getName()+"$Stub").getMethod("asInterface",IBinder.class).invoke(null,binder);
 }

 // Invoked by app_process. Framework methods vary by ROM, so fail closed if unavailable.
 public static void main(String[] args){
  try{
   if(android.os.Process.myUid()!=0 || args.length!=4)throw new SecurityException();
   int uid=Integer.parseInt(args[0]),id=Integer.parseInt(args[1]);
   int vendor=Integer.parseInt(args[2]),product=Integer.parseInt(args[3]);
   UserHandle user=UserHandle.getUserHandleForUid(uid);
   int userId=(int)UserHandle.class.getMethod("getIdentifier").invoke(user);
   Class<?> pm=Class.forName("android.content.pm.IPackageManager");
   Object packages=service("package",pm);
   int installed;
   try{
    installed=(int)pm.getMethod("getPackageUid",String.class,long.class,int.class)
      .invoke(packages,"org.tapyinz.bsdr",0L,userId);
   }catch(NoSuchMethodException older){
    installed=(int)pm.getMethod("getPackageUid",String.class,int.class,int.class)
      .invoke(packages,"org.tapyinz.bsdr",0,userId);
   }
   if(uid<0 || installed!=uid)throw new SecurityException();
   Class<?> api=Class.forName("android.hardware.usb.IUsbManager");
   Object usb=service("usb",api);
   Bundle devices=new Bundle();
   api.getMethod("getDeviceList",Bundle.class).invoke(usb,devices);
   for(String key:devices.keySet()){
    UsbDevice d=devices.getParcelable(key);
    if(d.getDeviceId()!=id || d.getVendorId()!=vendor || d.getProductId()!=product || !supported(d))continue;
    api.getMethod("setDevicePersistentPermission",UsbDevice.class,int.class,UserHandle.class,boolean.class)
       .invoke(usb,d,uid,user,true);
    System.out.println("BSDR USB access saved");
    return;
   }
  }catch(Exception|LinkageError e){
   System.err.println("USB access unavailable: "+e.getClass().getSimpleName());
  }
  System.exit(1);
 }
}
