package org.tapyinz.bsdr;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.drawable.AdaptiveIconDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import java.io.File;
import java.io.FileOutputStream;

/** Explicit development-only preview of the installed Android icon resource. */
final class IconCheck {
 static void export(Context context) throws Exception {
  Drawable icon=context.getPackageManager().getApplicationIcon(context.getPackageName());
  if(!(icon instanceof AdaptiveIconDrawable))throw new IllegalStateException("Icon is not adaptive");
  Drawable background=((AdaptiveIconDrawable)icon).getBackground();
  if(!(background instanceof ColorDrawable)||((ColorDrawable)background).getColor()!=Color.BLACK)throw new IllegalStateException("Icon background is not black");
  Bitmap bitmap=Bitmap.createBitmap(320,280,Bitmap.Config.ARGB_8888);Canvas canvas=new Canvas(bitmap);Paint paint=new Paint();
  for(int row=0;row<2;row++){paint.setColor(row==0?0xffeeeeee:0xff222831);canvas.drawRect(0,row*140,320,(row+1)*140,paint);int left=8;for(int size:new int[]{128,48,32}){int top=row*140+(140-size)/2;icon.setBounds(left,top,left+size,top+size);icon.draw(canvas);left+=size+16;}}
  try(FileOutputStream out=new FileOutputStream(new File(context.getFilesDir(),"icon-check.png"))){bitmap.compress(Bitmap.CompressFormat.PNG,100,out);}
  try(FileOutputStream out=new FileOutputStream(new File(context.getFilesDir(),"icon-check.txt"))){out.write("PASS adaptive icon, opaque black background; actual device mask at 128/48/32px on light/dark surfaces\n".getBytes("UTF-8"));}
 }
}
