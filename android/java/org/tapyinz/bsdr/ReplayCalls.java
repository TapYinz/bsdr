package org.tapyinz.bsdr;

import android.graphics.*;
import android.view.View;
import org.json.*;
import java.util.Locale;

final class ReplayCalls extends View {
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int[] columns={1,12,25,33,54};
    private String[][] cells={};
    private int[] fg={},bg={};
    private String idle="";
    private float cw,row,size;
    private final float zoom;
    ReplayCalls(MainActivity owner){
        super(owner);
        zoom=owner.playingZoom();
        paint.setTypeface(Typeface.MONOSPACE);
        setBackgroundColor(0xff0c1015);
    }
    void snapshot(JSONObject frame)throws JSONException{
        JSONArray calls=frame.getJSONArray("calls");
        int count=calls.length();
        cells=new String[count][4];fg=new int[count];bg=new int[count];
        for(int i=0;i<count;i++){
            JSONArray call=calls.getJSONArray(i);
            cells[i][0]=call.getString(0);
            cells[i][1]=String.format(Locale.US,"%.5f",call.getDouble(1));
            cells[i][2]=call.getString(2);
            cells[i][3]=call.getString(3);
            fg[i]=0xff000000|call.optInt(6,0xc8d2dc);
            bg[i]=0xff000000|call.optInt(7,0x203d49);
        }
        idle=String.format(Locale.US,"%.6f MHz   %s",frame.getDouble("mhz"),frame.getString("profile"));
        requestLayout();invalidate();
    }
    @Override protected void onMeasure(int w,int h){
        int width=MeasureSpec.getSize(w);
        cw=width/54f;
        size=Math.min(cw/.602f*1.28f,16*getResources().getDisplayMetrics().density)*zoom;
        row=size*1.45f;
        setMeasuredDimension(width,resolveSize((int)Math.ceil((1+Math.max(1,cells.length))*row),h));
    }
    @Override protected void onDraw(Canvas c){
        for(int r=0;r<=cells.length;r++){
            for(int col=0;col<4;col++){
                String text=r==0?CallTable.LABELS[col]:cells[r-1][col];
                CallTable.cell(c,paint,col,text,r==0,columns[col]*cw,columns[col+1]-columns[col],
                    cw,r*row,row,r==0?size*.8f:size,r==0?0:col==0?fg[r-1]:0xffc8d2dc,r==0?0:bg[r-1]);
            }
        }
        if(cells.length==0){
            paint.setTextScaleX(1);paint.setColor(0xff9bafbf);paint.setFakeBoldText(false);
            c.drawText(idle,cw,row*1.8f,paint);
        }
    }
}
