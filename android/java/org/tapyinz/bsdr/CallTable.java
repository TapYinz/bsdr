package org.tapyinz.bsdr;

import android.graphics.Canvas;
import android.graphics.Paint;

// Both the live dashboard and the playhead use the same cell geometry.
final class CallTable {
    static final String[] LABELS={"STATUS","FREQ MHz","TGID","NAME"};
    static void cell(Canvas canvas,Paint paint,int col,String text,boolean heading,
                     float left,float cells,float cw,float top,float height,float size,int fg,int bg){
        float width=(cells-(col==0?1.35f:col==3?.35f:1f))*cw;
        if(width<=0)return;
        paint.setTextScaleX(1);
        paint.setTextSize(size);
        paint.setFakeBoldText(heading||col==0);
        if(!heading && col==0){
            paint.setColor(bg);
            float inset=height*.08f;
            canvas.drawRect(left,top+inset,left+width,top+height-inset,paint);
        }
        paint.setColor(heading?0xff748596:fg);
        float measured=paint.measureText(text);
        if(measured>width)paint.setTextScaleX(width/measured*.99f);
        canvas.drawText(text,left,top+(height-paint.ascent()-paint.descent())/2,paint);
    }
}
