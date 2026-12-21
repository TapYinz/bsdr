package org.tapyinz.bsdr;

import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.widget.EditText;
import java.math.BigDecimal;
import java.util.ArrayList;
import java.util.Locale;
import org.json.JSONArray;
import org.json.JSONObject;
import org.json.JSONException;

/** A place-value tuning wheel. Keep the dial and saved channels in integer Hz. */
final class SingleTuner {
    private static final int BG=0xff0c1015, FG=0xffc8d2dc, DIM=0xff849bad, TEAL=0xff6cd4cb, GOLD=0xfff2c879;
    private static final String[] names={"Trunk","NFM","AM","FM"};
    private static final int[] defaults={0,162550000,121500000,99500000};
    private static final int[] units={1000000000,100000000,10000000,1000000,100000,10000,1000,100,10,1};
    private static final int[] steps={1,10,100,500,1000,2500,5000,6250,10000,12500,25000,50000,100000,200000,1000000};
    private final TerminalView view;
    private final MainActivity activity;
    private final SharedPreferences prefs;
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final ArrayList<Hit> hits=new ArrayList<>();
    private JSONArray bookmarks;
    private int scroll,visible,step,place=-1;
    private float row,downX,downY;
    private int startHz,startScroll,dragStep;
    private Hit held;
    private boolean dragging;
    int mode,hz;
    boolean offline=true;
    private static final class Hit {
        final RectF box;
        final String action;
        Hit(RectF r,String a){box=r;action=a;}
    }
    SingleTuner(MainActivity a,TerminalView v){
        activity=a;view=v;
        prefs=a.getSharedPreferences("single",0);
        paint.setTypeface(Typeface.MONOSPACE);
        paint.setTextAlign(Paint.Align.CENTER);
        try{bookmarks=new JSONArray(prefs.getString("channels","[]"));}
        catch(JSONException e){bookmarks=new JSONArray();}
    }
    void toggle(){select(mode==0?prefs.getInt("lastMode",1):0,0);}
    private void select(int next,int target){
        if(next==mode){if(target>0)tune(target);return;}
        if(!activity.canChangeMode())return;
        view.removeCallbacks(flush);saveDial();
        mode=next;held=null;place=-1;
        hz=target>0?target:prefs.getInt("dial"+mode,defaults[mode]);
        step=prefs.getInt("step"+mode,mode==3?100000:mode==2?25000:12500);
        if(mode!=0){prefs.edit().putInt("lastMode",mode).apply();saveDial();}
        activity.restartMode();
    }
    private void saveDial(){
        if(mode!=0)prefs.edit().putInt("dial"+mode,hz).putInt("step"+mode,step).apply();
    }
    private final Runnable flush=new Runnable(){public void run(){
        if(mode!=0){saveDial();view.send("\033[96;"+hz+"~");}
    }};
    private void tune(long value){
        int next=(int)Math.max(24000000L,Math.min(1766000000L,value));
        if(next==hz)return;
        hz=next;view.invalidate();
        view.removeCallbacks(flush);view.postDelayed(flush,45);
    }
    private static String mhz(int f){
        return String.format(Locale.ROOT,"%d.%06d",f/1000000,f%1000000);
    }
    private static String interval(int n){
        return n<1000?n+" Hz":BigDecimal.valueOf(n,3).stripTrailingZeros().toPlainString()+" kHz";
    }
    private int increment(){return place<0?step:units[place];}
    private void text(Canvas c,String label,float x,float y,float width,float size,int color){
        paint.setColor(color);paint.setTextSize(size);
        float measured=paint.measureText(label);
        if(measured>width)paint.setTextSize(size*width/measured);
        c.drawText(label,x,y-(paint.ascent()+paint.descent())/2,paint);
    }
    private void button(Canvas c,String id,String label,float x,float y,float w,float h,int color){
        hits.add(new Hit(new RectF(x-w/2,y-h/2,x+w/2,y+h/2),id));
        text(c,label,x,y,w*.94f,h*.59f,color);
    }
    void draw(Canvas c,float left,float top,float right,float bottom,float cell){
        hits.clear();
        float w=right-left,h=bottom-top,mid=(left+right)/2;
        boolean compact=w>h;
        row=Math.min(h/(compact?8.6f:13),cell*(compact?1.65f:2.25f));
        float r=row;
        paint.setColor(BG);c.drawRect(0,top,view.getWidth(),bottom,paint);
        paint.setColor(0xff384858);paint.setStrokeWidth(2);
        c.drawLine(left,top+r,right,top+r,paint);
        text(c,"2 SINGLE",left+w*.12f,top+r*.48f,w*.23f,r*.55f,TEAL);
        for(int i=0;i<4;i++){
            int m=(i+1)%4;
            button(c,"mode"+m,"["+names[m]+"]",left+w*(.33f+i*.18f),top+r*.48f,w*.175f,r*.95f,mode==m?GOLD:DIM);
        }
        int delta=increment();
        float cy=top+r*2.45f;
        float pitch=Math.min(w/14.6f,r*.92f);
        String digits=String.format(Locale.ROOT,"%010d",hz);
        for(int i=0;i<10;i++){
            float x=mid+(i-4.5f+(i<4?-.4f:.4f))*pitch;
            int digit=digits.charAt(i)-'0';
            text(c,""+((digit+1)%10),x,cy-r*.97f,pitch,.48f*r,DIM);
            text(c,""+((digit+9)%10),x,cy+r*.97f,pitch,.48f*r,DIM);
            if(place==i){paint.setColor(0xff25333c);c.drawRect(x-pitch*.49f,cy-r*.53f,x+pitch*.49f,cy+r*.53f,paint);}
            button(c,"digit"+i,String.valueOf(digits.charAt(i)),x,cy,pitch,1.95f*r,place==i?GOLD:i==0&&digit==0?DIM:FG);
            hits.get(hits.size()-1).box.inset(0,-.39f*r);
        }
        text(c,".",mid-pitch,cy,pitch*.8f,r*1.1f,TEAL);
        button(c,"minus","[-]",left+w*.06f,cy,w*.11f,1.4f*r,GOLD);
        button(c,"plus","[+]",right-w*.06f,cy,w*.11f,1.4f*r,GOLD);
        float y=top+r*4.45f;
        button(c,"enter","[Set MHz]",left+w*.15f,y,w*.29f,r,TEAL);
        button(c,"steps","["+interval(delta)+"]",mid,y,w*.39f,r,GOLD);
        button(c,"save","[+ Save]",right-w*.15f,y,w*.29f,r,TEAL);
        y+=r;
        paint.setColor(0xff384858);c.drawLine(left,y-r*.5f,right,y-r*.5f,paint);
        text(c,"BOOKMARKS  "+bookmarks.length(),left+w*.2f,y,w*.39f,.53f*r,TEAL);
        text(c,offline?"NO INPUT":"SINGLE / "+names[mode],right-w*.24f,y,w*.46f,.48f*r,DIM);
        y+=r;
        visible=Math.max(1,(int)((bottom-y)/r+.5f));
        scroll=Math.max(0,Math.min(scroll,bookmarks.length()-visible));
        if(bookmarks.length()==0){
            text(c,"Swipe a digit or tap Set MHz",mid,y,w*.95f,r*.55f,FG);
            text(c,"[+ Save] bookmarks this channel",mid,y+r,w*.95f,r*.48f,DIM);
        }
        for(int i=scroll;i<Math.min(bookmarks.length(),scroll+visible);i++,y+=r){
            JSONObject item=bookmarks.optJSONObject(i);
            int f=item.optInt("hz"),m=item.optInt("mode");
            boolean active=f==hz&&m==mode;
            String title=item.optString("name");
            if(title.length()>16)title=title.substring(0,15)+"…";
            text(c,title,left+w*.21f,y,w*.39f,r*.56f,active?GOLD:FG);
            text(c,mhz(f)+" "+names[m],left+w*.64f,y,w*.44f,r*.54f,active?GOLD:TEAL);
            hits.add(new Hit(new RectF(left,y-r*.5f,left+w*.87f,y+r*.5f),"load"+i));
            button(c,"remove"+i,"[x]",left+w*.935f,y,w*.13f,r,DIM);
            if((i==scroll&&scroll>0)||(i==scroll+visible-1&&i+1<bookmarks.length()))
                text(c,i==scroll?"▲":"▼",left,y,r*.55f,r*.48f,GOLD);
        }
    }
    boolean touch(MotionEvent e,float top,boolean settings){
        int action=e.getActionMasked();float x=e.getX(),y=e.getY();
        if(action==MotionEvent.ACTION_DOWN){
            held=null;
            if(y<top)return false;
            if(settings){view.send("\033");return true;}
            held=new Hit(new RectF(),"");
            for(Hit hit:hits)if(hit.box.contains(x,y)){held=hit;break;}
            downX=x;downY=y;startHz=hz;startScroll=scroll;dragging=false;
            dragStep=held.action.startsWith("digit")?units[Integer.parseInt(held.action.substring(5))]:increment();
            return true;
        }
        if(held==null)return false;
        String a=held.action;
        if(action==MotionEvent.ACTION_CANCEL){held=null;return true;}
        if(action==MotionEvent.ACTION_MOVE||action==MotionEvent.ACTION_UP){
            float dy=downY-y,dx=x-downX;
            if(Math.hypot(dx,dy)>row*.25f)dragging=true;
            if(dragging){
                if(a.startsWith("digit")||a.equals("steps")){
                    if(a.startsWith("digit"))place=Integer.parseInt(a.substring(5));
                    tune(startHz+(long)Math.round(dy/(row*.65f))*dragStep);
                }else scroll=startScroll+Math.round(dy/row);
                view.invalidate();
            }
            if(action==MotionEvent.ACTION_UP){
                boolean tap=!dragging&&held.box.contains(x,y);
                held=null;
                if(tap){activate(a,downY-heldCenter(a));view.performClick();view.invalidate();}
            }
        }
        return true;
    }
    boolean key(int code){
        switch(code){
        case KeyEvent.KEYCODE_DPAD_LEFT:place=place<0?5:Math.max(0,place-1);break;
        case KeyEvent.KEYCODE_DPAD_RIGHT:place=place<0?5:Math.min(9,place+1);break;
        case KeyEvent.KEYCODE_DPAD_UP:tune((long)hz+increment());break;
        case KeyEvent.KEYCODE_DPAD_DOWN:tune((long)hz-increment());break;
        case KeyEvent.KEYCODE_ENTER:
        case KeyEvent.KEYCODE_SPACE:case KeyEvent.KEYCODE_F9:return false;
        default:return code!=KeyEvent.KEYCODE_BACK;
        }
        view.invalidate();return true;
    }
    private void activate(String a,float offset){
        if(a.startsWith("mode"))select(Integer.parseInt(a.substring(4)),0);
        else if(a.startsWith("digit")){
            place=Integer.parseInt(a.substring(5));
            if(Math.abs(offset)>row*.53f)tune(hz+(offset<0?1L:-1L)*increment());
        }else if(a.equals("plus")||a.equals("minus"))tune(hz+(a.equals("plus")?1L:-1L)*increment());
        else if(a.equals("enter")||a.equals("save"))entry(a.equals("save"));
        else if(a.equals("steps")){
            String[] labels=new String[steps.length];
            for(int i=0;i<steps.length;i++)labels[i]=interval(steps[i]);
            new AlertDialog.Builder(activity).setTitle("Tuning step").setItems(labels,(d,i)->{
                place=-1;step=steps[i];saveDial();view.invalidate();
            }).show();
        }else if(a.startsWith("load")){
            JSONObject b=bookmarks.optJSONObject(Integer.parseInt(a.substring(4)));
            select(b.optInt("mode"),b.optInt("hz"));
        }else if(a.startsWith("remove")){
            int i=Integer.parseInt(a.substring(6));
            new AlertDialog.Builder(activity).setTitle("Remove "+bookmarks.optJSONObject(i).optString("name")+"?")
              .setNegativeButton("Cancel",null).setPositiveButton("Remove",(d,k)->{bookmarks.remove(i);saveList();}).show();
        }
    }
    private float heldCenter(String action){
        for(Hit hit:hits)if(action.equals(hit.action))return hit.box.centerY();
        return downY;
    }
    private void saveList(){prefs.edit().putString("channels",bookmarks.toString()).apply();view.invalidate();}
    private void entry(boolean saving){
        EditText input=new EditText(activity);
        input.setSingleLine();
        input.setInputType(saving?InputType.TYPE_CLASS_TEXT:InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_FLAG_DECIMAL);
        input.setText(mhz(hz));input.selectAll();
        AlertDialog dialog=new AlertDialog.Builder(activity).setTitle(saving?"Bookmark "+names[mode]+" · "+mhz(hz):"Frequency in MHz")
            .setView(input).setPositiveButton(saving?"Save":"Tune",null).setNegativeButton("Cancel",null).show();
        dialog.setCanceledOnTouchOutside(true);
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String raw=input.getText().toString().trim();
            if(saving){
                try{
                    JSONObject item=new JSONObject().put("name",raw.isEmpty()?mhz(hz):raw).put("mode",mode).put("hz",hz);
                    for(int i=bookmarks.length()-1;i>=0;i--){
                        JSONObject old=bookmarks.optJSONObject(i);
                        if(old.optInt("hz")==hz && old.optInt("mode")==mode)bookmarks.remove(i);
                    }
                    bookmarks.put(item);scroll=bookmarks.length()-1;saveList();
                }catch(JSONException ex){input.setError("Could not save");return;}
            }else{
                try{
                    if(!raw.matches("[0-9]{1,4}([.,][0-9]{1,6})?"))throw new NumberFormatException();
                    int value=new BigDecimal(raw.replace(',','.')).movePointRight(6).intValueExact();
                    if(value<24000000||value>1766000000)throw new NumberFormatException();
                    tune(value);
                }catch(ArithmeticException|NumberFormatException ex){input.setError("Enter 24 to 1766 MHz, up to six decimals");return;}
            }
            dialog.dismiss();
        });
        input.setOnEditorActionListener((v,action,event)->{
            if(event==null || event.getAction()==KeyEvent.ACTION_DOWN)
                dialog.getButton(AlertDialog.BUTTON_POSITIVE).performClick();
            return true;
        });
        input.requestFocus();
        if(dialog.getWindow()!=null)dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
    }
    void debug(JSONObject state)throws JSONException{
        state.put("singleMode",mode).put("tuneHz",hz).put("bookmarks",bookmarks.length());
        JSONObject controls=new JSONObject();
        for(Hit hit:hits)controls.put(hit.action,new JSONArray(new float[]{hit.box.centerX(),hit.box.centerY()}));
        state.put("dialControls",controls);
    }
}
