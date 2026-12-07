package org.tapyinz.bsdr;
final class Native {
 static {System.loadLibrary("bsdr_android");}
 static native void start(String home,boolean demo,int fd);
 static native byte[] read();
 static native void write(byte[] data);
 static native void resize(int columns,int rows);
 static native void stop();
 static native int selfTest();
}
