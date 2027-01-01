package org.tapyinz.bsdr;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Path;
import android.graphics.LinearGradient;
import android.graphics.Shader;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.view.HapticFeedbackConstants;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import org.json.JSONArray;
import org.json.JSONObject;

/** Native BSDR terminal cells plus touch gestures and a contextual keyboard. */
final class TerminalView extends View implements InputManager.InputDeviceListener {
 private static final int BG=0xff0c1015,FG=0xffc8d2dc,ACCENT=0xff6cd4cb,ORANGE=0xfff2c879;
 private int cols=110,rows=23,x=0,y=0,fg=FG,bg=BG;
 private char[][] chars;private int[][] foreground,background;private boolean[][] bold,underline;
 private boolean strong=false,line=false,cursor=false,profileInPanel1=false,requestedRedraw=false;
 private int canvasGeneration=0;
 private int aliasFontTop,aliasFontBottom,aliasLeft,aliasCount;
 private float aliasRowHeight(){
  return aliasCount==0?ch:(aliasFontBottom-aliasFontTop-1)*ch/aliasCount;
 }
 // Match the two tables without clipping a crowded call list or shrinking mute targets.
 private float callRowHeight(){
  float preferred=aliasCount>0?aliasRowHeight():2f*ch;
  if(!callTable() || callCount==0)return preferred;
  return Math.min(Math.min(2f*ch,preferred),(callBottom-callHeader-1)*ch/callCount);
 }
 private float dashboardTextSize(float base){
  float height=aliasCount>0?Math.min(aliasRowHeight(),callRowHeight()):callRowHeight();
  return base*Math.min(1.28f,height/ch);
 }
 private synchronized int aliasTouchRow(int column,float py,int row){
  float offset=py-(aliasFontTop+1)*ch;
  if(aliasCount==0 || column<aliasLeft-1 || column>=cols-1 || offset<0 || py>=aliasFontBottom*ch)return row;
  return aliasFontTop+1+Math.min(aliasCount-1,(int)(offset/aliasRowHeight()));
 }
 private final Path scrollArrow=new Path();
 private void drawArrow(Canvas canvas,float x,float y,boolean up){
  float radius=cw*.49f,dy=up?-radius:radius;
  scrollArrow.rewind();
  scrollArrow.moveTo(x,y+dy);
  scrollArrow.lineTo(x-radius,y-dy*.7f);
  scrollArrow.lineTo(x+radius,y-dy*.7f);
  scrollArrow.close();
  paint.setColor(ORANGE);
  canvas.drawPath(scrollArrow,paint);
 }
 private void drawAliases(Canvas canvas){
  float height=aliasRowHeight(),old=paint.getTextSize();
  paint.setTextSize(tableFont(old,height,ALIASES));
  float center=(height-paint.ascent()-paint.descent())/2;
  int[] edges={aliasLeft-1,aliasLeft,cols-23,cols-11,cols-1};
  for(int i=0;i<aliasCount;i++){
   int source=aliasFontTop+1+i;
   float top=(aliasFontTop+1)*ch+i*height;
   paint.setColor(background[source][aliasLeft]);
   canvas.drawRect(originX+(aliasLeft-1)*cw,top,originX+(cols-1)*cw,top+height,paint);
   char marker=chars[source][cols-2];
   boolean arrow=marker=='▲'||marker=='▼';
   edges[4]=cols-(arrow?2:1);
   if(arrow)drawArrow(canvas,originX+(cols-1.5f)*cw,top+height/2,marker=='▲');
   for(int k=0;k<edges.length-1;k++){
    int start=edges[k],end=edges[k+1];
    while(end>start && chars[source][end-1]==' ')end--;
    if(start==end)continue;
    paint.setFakeBoldText(bold[source][start]);
    paint.setColor(foreground[source][start]);
    paint.setTextScaleX(1f);
    float width=(edges[k+1]-start-(k==0?0:k==3?.45f:1f))*cw;
    float measured=paint.measureText(chars[source],start,end-start);
    if(measured>width)paint.setTextScaleX(width/measured);
    canvas.drawText(chars[source],start,end-start,originX+start*cw,top+center,paint);
   }
  }
  paint.setTextScaleX(1f);paint.setFakeBoldText(false);paint.setTextSize(old);
 }
 private int escape=0;private final StringBuilder sequence=new StringBuilder();
 private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
 private final Paint spectrumPaint=new Paint(Paint.ANTI_ALIAS_FLAG);
 private final Path spectrumLine=new Path(),spectrumFill=new Path();
 private static final class SpectrumFrame {final int cols,rows,top,bottom;final float[] levels;SpectrumFrame(int c,int r,int t,int b,float[] v){cols=c;rows=r;top=t;bottom=b;levels=v;}}
 private volatile SpectrumFrame spectrumFrame;
 private int filterStart,callHeader,callBottom,callEdge,callCount,callCols,callRows;
 private boolean callTable(){return callCols==cols&&callRows==rows&&callHeader>0&&callBottom>callHeader&&callEdge>31;}
 private void drawCalls(Canvas canvas){if(!callTable())return;float old=paint.getTextSize(),rowHeight=callRowHeight(),textSize=tableFont(old,rowHeight,PLAYING);int[] starts={2,13,24,31},ends={12,24,31,callEdge};
  // Keep the terminal source offsets fixed, but give wide numeric values a gutter.
  int[] display=callEdge>=cols-1?new int[]{2,13,26,34,callEdge}:new int[]{2,13,24,31,callEdge};
  String[] labels=CallTable.LABELS;
  for(int row=0;row<=callCount;row++){int source=callHeader+row;float height=row==0?ch:rowHeight;float top=row==0?callHeader*ch:(callHeader+1)*ch+(row-1)*rowHeight;paint.setColor(row==0?BG:background[source][1]);canvas.drawRect(originX+cw,top,originX+callEdge*cw,top+height,paint);
   for(int col=0;col<4;col++){paint.setTextScaleX(1f);String text=row==0?labels[col]:new String(chars[source],starts[col],ends[col]-starts[col]).trim();float left=originX+display[col]*cw;
    CallTable.cell(canvas,paint,col,text,row==0,left,display[col+1]-display[col],cw,
        top,height,row==0?old:textSize,foreground[source][starts[col]],background[source][2]);
   }
  }
  paint.setTextScaleX(1f);
  if(callCount==0){
   String message=new String(chars[Math.min(rows-1,callHeader+2)]).trim();
   paint.setTextSize(old*zoom[PLAYING]);
   float width=(callEdge-4)*cw;
   if(paint.measureText(message)>width)paint.setTextScaleX(width/paint.measureText(message));
   paint.setColor(0xff748596);
   canvas.drawText(message,originX+3*cw,(callHeader+2)*ch+baseline,paint);
   paint.setTextScaleX(1f);
  }
  paint.setTextSize(old);paint.setFakeBoldText(false);
 }
 private volatile long spectrumFrames=0,drawFrames=0;
 private void drawSpectrum(Canvas canvas){SpectrumFrame frame=spectrumFrame;if(frame==null||frame.cols!=cols||frame.rows!=rows||frame.levels.length<2||frame.bottom<=frame.top)return;
  float left=originX+2*cw,right=originX+(cols-2)*cw,top=frame.top*ch,bottom=frame.bottom*ch;
  canvas.save();canvas.clipRect(left,top,right,bottom);spectrumPaint.setShader(null);spectrumPaint.setStyle(Paint.Style.STROKE);spectrumPaint.setStrokeWidth(1);spectrumPaint.setColor(0xff1d2c35);
  for(int i=1;i<4;i++){float yy=top+(bottom-top)*i/4f;canvas.drawLine(left,yy,right,yy,spectrumPaint);}
  spectrumLine.rewind();for(int i=0;i<frame.levels.length;i++){float xx=left+(right-left)*i/(frame.levels.length-1),yy=bottom-frame.levels[i]*(bottom-top);if(i==0)spectrumLine.moveTo(xx,yy);else spectrumLine.lineTo(xx,yy);}
  spectrumFill.set(spectrumLine);spectrumFill.lineTo(right,bottom);spectrumFill.lineTo(left,bottom);spectrumFill.close();spectrumPaint.setStyle(Paint.Style.FILL);spectrumPaint.setShader(new LinearGradient(0,top,0,bottom,0x606cd4cb,0x106cd4cb,Shader.TileMode.CLAMP));canvas.drawPath(spectrumFill,spectrumPaint);
  spectrumPaint.setShader(null);spectrumPaint.setStyle(Paint.Style.STROKE);spectrumPaint.setStrokeWidth(Math.max(1.5f,getResources().getDisplayMetrics().density*.8f));spectrumPaint.setStrokeJoin(Paint.Join.ROUND);spectrumPaint.setColor(ACCENT);canvas.drawPath(spectrumLine,spectrumPaint);canvas.restore();
 }

 private float cw=10,ch=21,baseline=16,originX=0,originY=0,downX,downY;
 private int downSetting=-1,lastNotch=0,startVolume=0,lastVolume=-1;
 private volatile int dragMode=0,profileField=-2,spectrumPanelRows=0,lowerPanelRow=0;
 private boolean tracking=false,graphStart=false,recordGesture=false,recordEligible=false,recordWasOn=false,recordStarted=false;
 private long recordDownAt;
 private final long recordHoldMillis=Math.max(500,android.view.ViewConfiguration.getLongPressTimeout());
 private volatile boolean hardwareKeyboard=false;
 private final InputManager inputs;
 SingleTuner tuner;
 private Runnable inputAction;
 private volatile boolean nativeRecording=false,playbackBusy;
 boolean canPlay(){return !nativeRecording && !playbackBusy;}
 private final RectF recBox=new RectF(),inputBox=new RectF();
 private void drawReceiverButton(Canvas canvas,RectF box,String label,float size,int dotColor){
  paint.setStyle(Paint.Style.FILL);
  paint.setColor(BG);
  canvas.drawRect(box,paint);
  paint.setStyle(Paint.Style.STROKE);
  paint.setStrokeWidth(Math.max(2f,cw*.12f));
  paint.setColor(ORANGE);
  canvas.drawRoundRect(box.left+2,box.top+2,box.right-2,box.bottom-2,4,4,paint);
  paint.setStyle(Paint.Style.FILL);
  paint.setFakeBoldText(true);
  paint.setTextSize(size*1.42f);
  paint.setColor(ACCENT);
  float center=box.centerX()-(dotColor==0?0:cw);
  canvas.drawText(label,center-paint.measureText(label)/2,box.centerY()-(paint.ascent()+paint.descent())/2,paint);
  if(dotColor!=0){
   paint.setColor(dotColor);
   canvas.drawCircle(center+3.7f*cw,box.centerY(),cw*.51f,paint);
  }
  paint.setFakeBoldText(false);
  paint.setTextSize(size);
 }
 private int menuScroll=0;private float menuDownY;private int menuDownSelection;private boolean menuDragged;
 private String menuTitle="";private String[] menuItems;private int menuSelected=0;private java.util.function.IntConsumer menuAction;
 private final ArrayList<RectF> menuBoxes=new ArrayList<>();
 void showPanelMenu(String title,String[] items,java.util.function.IntConsumer action){cancelRecordingHold();recordGesture=false;menuTitle=title;menuItems=items.clone();menuSelected=0;menuScroll=0;menuAction=action;send("\033[93;1~");invalidate();}
 boolean dismissPanelMenu(){if(menuItems==null)return false;cancelRecordingHold();recordGesture=false;menuItems=null;menuBoxes.clear();menuAction=null;send("\033[93;0~");invalidate();return true;}
 private void chooseMenu(int index){java.util.function.IntConsumer action=menuAction;dismissPanelMenu();if(action!=null)action.accept(index);}
 private float menuDownX,tilePitch;
 private void drawPanelMenu(Canvas canvas){
  float left=originX+cw,right=originX+(cols-1)*cw,top=ch,bottom=(panelSplit()-1)*ch;
  paint.setColor(BG);canvas.drawRect(left,top,right,bottom+ch,paint);
  borderPaint.setColor(foreground[panelSplit()-1][0]);
  float yBorder=rowCenter(panelSplit()-1);
  canvas.drawLine(Math.round(left),yBorder,Math.round(right),yBorder,borderPaint);
  menuBoxes.clear();
  float gap=cw*.65f,available=right-left-2*cw;
  int visible=Math.min(menuItems.length,Math.max(1,(int)(available/(3.55f*ch+gap))));
  float side=Math.min(bottom-top-.3f*ch,(available+gap)/visible-gap);
  if(visible>1)gap=Math.max(gap,Math.min(side*.55f,(available-visible*side)/(visible-1)));
  tilePitch=side+gap;
  float x=(left+right-(tilePitch*visible-gap))/2,y=(top+bottom-side)/2;
  menuScroll=Math.max(0,Math.min(menuScroll,menuItems.length-visible));
  menuScroll=Math.min(menuSelected,Math.max(menuScroll,menuSelected-visible+1));
  Paint text=new Paint(paint);text.setTextAlign(Paint.Align.CENTER);
  for(int j=0;j<visible;j++){
   int i=menuScroll+j;
   RectF box=new RectF(x,y,x+side,y+side);menuBoxes.add(box);x+=tilePitch;
   String raw=menuItems[i];
   boolean active=raw.endsWith(" / active"),focus=i==menuSelected;
   String title=raw.split(" / ")[0],sub="";
   if(raw.equals("Playback"))sub="Sessions";
   else if(raw.startsWith("RTL-SDR")||raw.startsWith("Unsupported")){
    title=raw.startsWith("RTL")?"RTL-SDR":"No RTL";
    sub="USB "+(i-1);
   }
   else if(raw.startsWith("Single")||raw.startsWith("Trunk"))sub="Mode";

   if(active)sub="Active";
   paint.setColor(focus?0xff203d49:0xff12212b);canvas.drawRect(box,paint);
   paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(Math.max(1.5f,cw*.09f));
   paint.setColor(focus?ORANGE:active?ACCENT:0xff384858);canvas.drawRect(box,paint);paint.setStyle(Paint.Style.FILL);
   text.setColor(ACCENT);text.setTextSize(Math.min(.78f*ch,.21f*side));
   canvas.drawText(title,box.centerX(),y+side*.48f,text);
   text.setColor(active?ORANGE:0xff9bafbf);text.setTextSize(Math.min(ch*.59f,.17f*side));
   canvas.drawText(sub,box.centerX(),y+side*.76f,text);
  }
  text.setTextSize(ch*.85f);text.setColor(ORANGE);
  if(menuScroll>0)canvas.drawText("‹",left+cw/2,y+side*.6f,text);
  if(menuScroll+visible<menuItems.length)canvas.drawText("›",right-cw/2,y+side*.6f,text);
  if(bottom-top-side>2.2f*ch){
   text.setTextSize(ch*.65f);
   canvas.drawText(menuTitle,(left+right)/2,y-.45f*ch,text);
   text.setColor(FG);
   String detail=menuItems[menuSelected];
   if(text.measureText(detail)>available)detail=detail.substring(0,text.breakText(detail,true,available-2*cw,null))+"…";
   canvas.drawText(detail,(left+right)/2,y+side+ch,text);
  }
 }
 private boolean symbols=false,shift=false,oskGesture=false;
 private Key pressedKey;
 private final ArrayList<Key> keyboardKeys=new ArrayList<>();
 private final ArrayDeque<String> haptics=new ArrayDeque<>();
 private boolean pulsePosted=false;
 private volatile long tickRequests=0,startRequests=0,stopRequests=0,keyRequests=0,hapticAccepted=0;
 private static final class Key {final String label;final RectF box;Key(String label,RectF box){this.label=label;this.box=box;}}
 private final Runnable pulse=new Runnable(){@Override public void run(){pulsePosted=false;if(!hasWindowFocus()||!isShown()){haptics.clear();return;}String kind=haptics.poll();if(kind==null)return;
  int feedback=HapticFeedbackConstants.CLOCK_TICK;
  if(kind.equals("start")){startRequests++;feedback=Build.VERSION.SDK_INT>=30?HapticFeedbackConstants.CONFIRM:HapticFeedbackConstants.LONG_PRESS;}
  else if(kind.equals("stop")){stopRequests++;feedback=HapticFeedbackConstants.CONTEXT_CLICK;}
  else if(kind.equals("key"))keyRequests++;else tickRequests++;
  if(performHapticFeedback(feedback))hapticAccepted++;
  if(!haptics.isEmpty()){pulsePosted=true;postDelayed(this,25);}
 }};
 private final Runnable recordHold=()->{if(!recordGesture||!recordEligible||recordWasOn||!hasWindowFocus()||!isShown())return;recordStarted=true;if(!recordingEnabled())clickRecorder();invalidate();};
 TerminalView(Context context){super(context);for(int i=0;i<groups.length;i++)zoom[i]=fontPrefs().getFloat(groups[i],1);inputs=(InputManager)context.getSystemService(Context.INPUT_SERVICE);setFocusable(true);setFocusableInTouchMode(true);setHapticFeedbackEnabled(true);paint.setTypeface(Typeface.MONOSPACE);reset();setContentDescription("BSDR terminal. Swipe up or down on the graph for volume, settings vertically, lists to scroll. Hold Rec to start; tap to stop.");}
 void setInputAction(Runnable action){inputAction=action;}
 synchronized void reset(){cancelRecordingHold();recordGesture=false;nativeRecording=false;requestedRedraw=false;canvasGeneration++;x=y=0;fg=FG;bg=BG;strong=line=cursor=false;escape=0;sequence.setLength(0);profileField=-2;profileInPanel1=false;aliasCount=aliasFontTop=aliasFontBottom=0;spectrumPanelRows=0;lowerPanelRow=0;spectrumFrame=null;symbols=shift=false;chars=new char[rows][cols];foreground=new int[rows][cols];background=new int[rows][cols];bold=new boolean[rows][cols];underline=new boolean[rows][cols];clear();postInvalidate();}
 private void clear(){for(int r=0;r<rows;r++){Arrays.fill(chars[r],' ');Arrays.fill(foreground[r],FG);Arrays.fill(background[r],BG);Arrays.fill(bold[r],false);Arrays.fill(underline[r],false);}}
 synchronized String snapshot(){StringBuilder out=new StringBuilder();for(char[] row:chars)out.append(row).append("\n");return out.toString();}
 void send(String value){Native.write(value.getBytes(StandardCharsets.UTF_8));}
 private void queueHaptic(String kind,int count){if(!hasWindowFocus())return;if(kind.equals("start")||kind.equals("stop")){haptics.clear();removeCallbacks(pulse);pulsePosted=false;}for(int i=0;i<count&&haptics.size()<4;i++)haptics.add(kind);if(!pulsePosted&&!haptics.isEmpty()){pulsePosted=true;post(pulse);}}
 private void osc(String value){String[] parts=value.split(";",-1);if(parts.length<3||!parts[0].equals("777"))return;
  try{if(parts[1].equals("layout")&&(parts.length==5||parts.length==6)){int c=Integer.parseInt(parts[2]),r=Integer.parseInt(parts[3]),split=Integer.parseInt(parts[4]);if(c==cols&&r==rows&&split>0&&split<rows-1){int lower=parts.length==6?Integer.parseInt(parts[5]):split;if(lower<split||lower>=rows-1)return;spectrumPanelRows=split;lowerPanelRow=lower;if(!requestedRedraw){requestedRedraw=true;int generation=canvasGeneration;postDelayed(()->{if(generation==canvasGeneration)send("\033[94~");},100);}postInvalidate();}}
   else if(parts[1].equals("busy"))playbackBusy=parts[2].equals("1");
   else if(parts[1].equals("textlock"))textSizeLocked=parts[2].equals("1");
   else if(parts[1].equals("recording")&&parts.length==3){nativeRecording=parts[2].equals("1");postInvalidate();}
   else if(parts[1].equals("aliases")&&parts.length==8){
    aliasFontTop=Integer.parseInt(parts[2]);aliasFontBottom=Integer.parseInt(parts[3]);
    aliasLeft=Integer.parseInt(parts[4]);aliasCount=Integer.parseInt(parts[5]);
    if(Integer.parseInt(parts[6])!=cols || Integer.parseInt(parts[7])!=rows ||
       aliasFontTop<=0 || aliasFontBottom>=rows || aliasLeft<2 || aliasLeft>=cols-23 ||
       aliasCount<0 || aliasCount>aliasFontBottom-aliasFontTop-1)aliasCount=aliasFontTop=aliasFontBottom=0;
   }
   else if(parts[1].equals("calls")&&parts.length==9){callCols=Integer.parseInt(parts[2]);callRows=Integer.parseInt(parts[3]);callHeader=Integer.parseInt(parts[4]);callBottom=Integer.parseInt(parts[5]);callEdge=Integer.parseInt(parts[6]);callCount=Integer.parseInt(parts[7]);filterStart=Integer.parseInt(parts[8]);if(callHeader<0||callBottom>=rows||callEdge>=cols||callCount<0||callHeader+callCount>=rows)callHeader=0;}
   else if(parts[1].equals("spectrum")&&parts.length==7){int c=Integer.parseInt(parts[2]),r=Integer.parseInt(parts[3]),top=Integer.parseInt(parts[4]),bottom=Integer.parseInt(parts[5]);String data=parts[6];if(data.isEmpty()){spectrumFrame=null;postInvalidate();return;}if(data.length()!=1536||c<1||r<1||top<1||bottom<=top||bottom>=r)return;float[] levels=new float[512];for(int i=0;i<levels.length;i++){int n=Integer.parseInt(data.substring(i*3,i*3+3),16);levels[i]=n/4095f;}spectrumFrame=new SpectrumFrame(c,r,top,bottom,levels);spectrumFrames++;postInvalidate();}
   else if(parts[1].equals("profile")){int field=Integer.parseInt(parts[2]);boolean upper=parts.length>3&&parts[3].equals("1");profileInPanel1=upper;if(field < -3 || field>10)return;post(()->{if(profileField!=field){cancelRecordingHold();profileField=field;symbols=field==3;keyboardKeys.clear();invalidate();}});}
   else if(parts[1].equals("haptic")&&parts.length==4){String kind=parts[2];int count=Math.min(4,Math.max(0,Integer.parseInt(parts[3])));if(kind.equals("tick")||kind.equals("start")||kind.equals("stop"))post(()->queueHaptic(kind,count));}
  }catch(NumberFormatException ignored){}
 }
 synchronized void feed(char[] text,int length){for(int i=0;i<length;i++){char c=text[i];
  if(escape==3){if(c==7){osc(sequence.toString());sequence.setLength(0);escape=0;}else if(c=='\\'&&sequence.length()>0&&sequence.charAt(sequence.length()-1)==27){sequence.setLength(sequence.length()-1);osc(sequence.toString());sequence.setLength(0);escape=0;}else if(sequence.length()<2048)sequence.append(c);else{escape=0;sequence.setLength(0);}continue;}
  if(escape==1){if(c=='['){escape=2;sequence.setLength(0);}else if(c==']'){escape=3;sequence.setLength(0);}else escape=0;continue;}
  if(escape==2){if(c>=0x40&&c<=0x7e){csi(c,sequence.toString());escape=0;}else if(sequence.length()<256)sequence.append(c);else escape=0;continue;}
  if(c==27){escape=1;continue;}if(c=='\r'){x=0;continue;}if(c=='\n'){y=Math.min(rows-1,y+1);continue;}if(c=='\b'){x=Math.max(0,x-1);continue;}if(c<' ')continue;
  if(x>=cols){x=0;y=Math.min(rows-1,y+1);}if(y>=0&&y<rows){chars[y][x]=c;foreground[y][x]=fg;background[y][x]=bg;bold[y][x]=strong;underline[y][x]=line;}x++;
 }postInvalidate();}
 private void csi(char code,String value){
  if(value.startsWith("?")){if(value.equals("?25"))cursor=code=='h';return;}
  String[] pieces=value.split(";",-1);int[] p=new int[pieces.length];
  try{for(int i=0;i<p.length;i++)p[i]=pieces[i].isEmpty()?0:Integer.parseInt(pieces[i]);}catch(NumberFormatException e){return;}
  if(code=='H'||code=='f'){y=Math.max(0,Math.min(rows-1,(p.length>0&&p[0]>0?p[0]:1)-1));x=Math.max(0,Math.min(cols-1,(p.length>1&&p[1]>0?p[1]:1)-1));}
  else if(code=='J'&&(p[0]==2||p[0]==3))clear();
  else if(code=='K'){int begin=p[0]==1?0:x,end=p[0]==0?cols:x+1;if(p[0]==2){begin=0;end=cols;}for(int i=begin;i<end&&i<cols;i++){chars[y][i]=' ';background[y][i]=bg;}}
  else if(code=='m')for(int i=0;i<p.length;i++){
   int a=p[i];if(a==0){fg=FG;bg=BG;strong=line=false;}else if(a==1)strong=true;else if(a==22)strong=false;else if(a==4)line=true;else if(a==24)line=false;
   else if((a==38||a==48)&&i+4<p.length&&p[i+1]==2){int color=0xff000000|((p[i+2]&255)<<16)|((p[i+3]&255)<<8)|(p[i+4]&255);if(a==38)fg=color;else bg=color;i+=4;}
   else if(a==39)fg=FG;else if(a==49)bg=BG;
  }
 }

 @Override protected synchronized void onSizeChanged(int w,int h,int oldW,int oldH){cancelRecordingHold();cols=w<h?56:96;
  int count=Math.max(21,Math.min(w<h?91:41,(int)(h/(w/(float)cols*2.05f))));if(count%2==0)count++;
  cw=Math.max(1f,Math.min(w/(float)cols,h/(count*2.05f)));paint.setTextSize(cw/0.602f);Paint.FontMetrics fm=paint.getFontMetrics();ch=h/(float)count;baseline=(ch-(fm.descent-fm.ascent))/2f-fm.ascent;
  if(count!=rows||chars[0].length!=cols){int field=profileField;boolean layer=symbols,upper=profileInPanel1;rows=count;reset();profileField=field;symbols=layer;profileInPanel1=upper;}originX=Math.max(0,(w-cols*cw)/2f);originY=0;Native.resize(cols,rows);
 }
 void resizeNative(){Native.resize(cols,rows);}
 private void outline(Canvas canvas,int headerRow,int start,int length){paint.setColor(ORANGE);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(Math.max(1.5f,cw*.09f));canvas.drawRoundRect(originX+start*cw+1,headerRow*ch+1,originX+(start+length)*cw-1,(headerRow+1)*ch-1,3,3,paint);paint.setStyle(Paint.Style.FILL);}
 private static final int PROFILES=0,ALIASES=1,PLAYING=2;
 private final String[] groups={"Profiles","Aliases","Now Playing"};
 private final float[] zoom={1,1,1};
 private int pinchGroup=-1;
 private float pinchSpan,pinchStart;
 private boolean pinchEnded,textSizeLocked;
 private android.content.SharedPreferences fontPrefs(){
  return getContext().getSharedPreferences("terminal-fonts",Context.MODE_PRIVATE);
 }
 private int groupAt(float px,float py){
  int col=(int)((px-originX)/cw),row=(int)(py/ch);
  if(row<lowerPanelStart()||row>=rows-1||col<0||col>=cols)return -1;
  if(profilePanel())return PROFILES;
  if(aliasFontTop>0 && col>=aliasLeft-1 && row>=aliasFontTop-1 && row<aliasFontBottom)return ALIASES;
  if(callTable() && col<callEdge && row>=callHeader-1 && row<callBottom)return PLAYING;
  return -1;
 }
 private boolean profilePanel(){
  int split=lowerPanelStart();
  if(split<0 || split>=rows)return false;
  String title=new String(chars[split]);
  return title.contains("2 Profiles") || title.contains("2 Sites");
 }
 // Lock the midpoint to one table. Consume the remaining finger's release as well.
 private synchronized boolean pinch(MotionEvent e){
  int action=e.getActionMasked();
  if(action==MotionEvent.ACTION_DOWN)pinchGroup=-1;
  if(pinchGroup<0){
   if(action!=MotionEvent.ACTION_POINTER_DOWN || e.getPointerCount()!=2 || menuItems!=null ||
      profileField>=0 || (tuner!=null && tuner.mode!=0))return false;
   pinchGroup=groupAt((e.getX(0)+e.getX(1))/2,(e.getY(0)+e.getY(1))/2);
   if(pinchGroup<0)return false;
   tracking=recordGesture=false;
   cancelRecordingHold();
   dragMode=0;
   pinchEnded=false;
   pinchStart=zoom[pinchGroup];
   pinchSpan=Math.max(1,span(e));
  }else if(action==MotionEvent.ACTION_POINTER_UP || action==MotionEvent.ACTION_POINTER_DOWN){
   pinchEnded=true;
  }else if(action==MotionEvent.ACTION_MOVE && !textSizeLocked && !pinchEnded && e.getPointerCount()==2){
   float value=Math.max(.7f,Math.min(2f,pinchStart*span(e)/pinchSpan));
   zoom[pinchGroup]=Math.abs(value-1)<.055f?1:value;
  }else if(action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL){
   if(action==MotionEvent.ACTION_CANCEL)zoom[pinchGroup]=pinchStart;
   else if(!textSizeLocked)fontPrefs().edit().putFloat(groups[pinchGroup],zoom[pinchGroup]).apply();
   pinchGroup=-1;
  }
  invalidate();
  return true;
 }
 private float span(MotionEvent e){
  return (float)Math.hypot(e.getX(1)-e.getX(0),e.getY(1)-e.getY(0));
 }
 float playingZoom(){return zoom[PLAYING];}
 private float tableFont(float base,float height,int group){
  float normal=dashboardTextSize(base);
  return Math.min(normal*zoom[group],Math.max(normal,height*.97f));
 }
 private int siteTop,siteEnd;
 private float siteHeight;
 private void measureSites(int split){
  siteTop=siteEnd=0;
  if(zoom[PROFILES]==1 || !profilePanel() || split+4>=rows)return;
  siteTop=split+1;
  siteEnd=rows-3;
  while(siteEnd>siteTop && new String(chars[siteEnd-1],1,cols-2).trim().isEmpty())siteEnd--;
  siteHeight=Math.min(ch*Math.max(1,zoom[PROFILES]),ch*(rows-3-siteTop)/Math.max(1,siteEnd-siteTop));
 }
 private int siteTouchRow(int row,float py){
  if(siteEnd<=siteTop || row<siteTop || row>=rows-3)return row;
  return siteTop+(int)((py-siteTop*ch)/siteHeight);
 }
 private void drawSites(Canvas canvas,float base){
  if(siteEnd<=siteTop)return;
  float size=Math.min(base*zoom[PROFILES],siteHeight*.97f);
  boolean columns=cols>56 && new String(chars[siteTop+2]).contains("SITES BY NAME");
  for(int r=siteTop;r<siteEnd;r++){
   float top=siteTop*ch+(r-siteTop)*siteHeight;
   int edge=columns && r>=siteTop+2?cols/2:cols-1;
   drawProfileCell(canvas,r,1,edge,top,size);
   if(edge<cols-1)drawProfileCell(canvas,r,edge,cols-1,top,size);
  }
  paint.setTextSize(base);
 }
 private void drawProfileCell(Canvas canvas,int r,int start,int end,float top,float size){
  float left=originX+start*cw,right=originX+end*cw,mid=top+siteHeight/2;
  paint.setColor(background[r][start]);
  canvas.drawRect(left,top,right,top+siteHeight,paint);
  char arrow=chars[r][end-1];
  if(arrow=='▲'||arrow=='▼'){
   drawArrow(canvas,right-cw/2,mid,arrow=='▲');
   end--;right-=cw;
  }
  while(start<end && chars[r][start]==' '){left+=cw;start++;}
  while(end>start && chars[r][end-1]==' ')end--;
  if(start==end)return;
  paint.setTextSize(size);
  paint.setFakeBoldText(bold[r][start]);
  paint.setTextScaleX(Math.min(1,(right-left)/paint.measureText(chars[r],start,end-start)));
  float y=mid-(paint.ascent()+paint.descent())/2;
  while(start<end){
   int stop=start+1;
   while(stop<end && foreground[r][stop]==foreground[r][start])stop++;
   paint.setColor(foreground[r][start]);
   canvas.drawText(chars[r],start,stop-start,left,y,paint);
   left+=paint.measureText(chars[r],start,stop-start);
   start=stop;
  }
  paint.setTextScaleX(1);
  paint.setFakeBoldText(false);
 }
 // Use shared pixel boundaries instead of the font's box-drawing glyph metrics.
 private final Paint borderPaint=new Paint(Paint.ANTI_ALIAS_FLAG);
 private final Path corner=new Path();
 private float columnCenter(int column){return Math.round(originX+(column+.5f)*cw);}
 private float rowCenter(int row){return Math.round(originY+(row+.5f)*ch);}
 private void drawBorder(Canvas canvas,int r,int c,int row){
  char glyph=chars[r][c];
  float x=columnCenter(c),y=rowCenter(row);
  float left=Math.round(originX+c*cw),right=Math.round(originX+(c+1)*cw);
  float top=Math.round(originY+row*ch),bottom=Math.round(originY+(row+1)*ch);
  borderPaint.setColor(foreground[r][c]);
  if(glyph=='─'){
   if(c>0 && chars[r][c-1]=='│')left=columnCenter(c-1);
   if(c+1<cols && chars[r][c+1]=='│')right=columnCenter(c+1);
   canvas.drawLine(left,y,right,y,borderPaint);
  }else if(glyph=='│'){
   if(r>0 && chars[r-1][c]=='─')top=rowCenter(row-1);
   if(r+1<rows && chars[r+1][c]=='─')bottom=rowCenter(row+1);
   canvas.drawLine(x,top,x,bottom,borderPaint);
  }else{
   boolean down=glyph=='╭'||glyph=='╮';
   float edge=glyph=='╭'||glyph=='╰'?right:left;
   float radius=Math.min(Math.abs(edge-x),ch/2);
   corner.rewind();
   corner.moveTo(edge,y);
   corner.quadTo(x,y,x,y+(down?radius:-radius));
   corner.lineTo(x,down?bottom:top);
   canvas.drawPath(corner,borderPaint);
  }
 }
 @Override protected synchronized void onDraw(Canvas canvas){drawFrames++;canvas.drawColor(BG);boolean profile=profileKeyboard();int split=lowerPanelStart();if(!profile&&(!showKeyboard()||inlineEditor())&&menuItems==null)drawSpectrum(canvas);
 measureSites(split);
 borderPaint.setStyle(Paint.Style.STROKE);
 borderPaint.setStrokeWidth(2*Math.max(1,Math.round(cw/20f)));
 int receiverRow=panelSplit()-1;
 if(receiverRow<0 || receiverRow>=rows || !new String(chars[receiverRow]).contains("Freq"))receiverRow=-1;
 float baseSize=paint.getTextSize();
 for(int r=0;r<rows;r++)for(int c=0;c<cols;c++){
  if(siteEnd>siteTop && r>=siteTop && r<rows-3 && c>0 && c<cols-1)continue;
  if(profile&&r>0&&(profileInPanel1?r>=split:r<split||r==rows-1))continue;
  if(!profile&&callTable()&&r>=callHeader&&r<callBottom&&c>=1&&c<callEdge)continue;
  if(!profile&&aliasCount>0&&r>aliasFontTop&&r<aliasFontBottom&&c>=aliasLeft-1&&c<cols-1)continue;
  int displayRow=profile&&!profileInPanel1&&r>=split?r-split+1:r;
  float xx=originX+c*cw,yy=originY+displayRow*ch;
  // Move the receiver readout backgrounds with the text below the taller buttons.
  float offset=!profile && receiverRow>0 && r>0 && r<=4 ? ch*.065f*(5-r) : 0;
  if(background[r][c]!=BG){paint.setColor(background[r][c]);canvas.drawRect(xx,yy+offset,xx+cw+.2f,yy+offset+ch+.2f,paint);}
  if("─│╭╮╰╯".indexOf(chars[r][c])>=0){
   drawBorder(canvas,r,c,displayRow);
   continue;
  }
  if(chars[r][c]=='▲'||chars[r][c]=='▼'){
   drawArrow(canvas,xx+cw/2,yy+ch/2,chars[r][c]=='▲');
   continue;
  }
  if(chars[r][c]=='⚙' && r==panelSplit()-1){
   outline(canvas,r,c-3,7);
   float cx=xx+cw/2,cy=yy+ch/2,radius=ch*.45f;
   canvas.save();
   paint.setColor(ACCENT);
   for(int tooth=0;tooth<8;tooth++){
    canvas.drawRect(cx-radius*.17f,cy-radius,cx+radius*.17f,cy-radius*.65f,paint);
    canvas.rotate(45,cx,cy);
   }
   canvas.restore();
   canvas.drawCircle(cx,cy,radius*.77f,paint);
   paint.setColor(BG);
   canvas.drawCircle(cx,cy,radius*.34f,paint);
   continue;
  }
  boolean enlarge=receiverRow>=0 && r<=receiverRow && !profile && chars[r][c]>' ' && chars[r][c]<127;
  float textY=yy+baseline;
  if(enlarge){
   paint.setTextSize(baseSize*(r==receiverRow?1.26f:1.18f));
   paint.setTextScaleX(r==receiverRow?.86f:.91f);
   textY=yy+(ch-paint.ascent()-paint.descent())/2;
   textY+=offset;
  }
  if(chars[r][c]!=' '){paint.setColor(foreground[r][c]);paint.setFakeBoldText(bold[r][c]);int block="▁▂▃▄▅▆▇█".indexOf(chars[r][c]);if(block>=0)canvas.drawRect(xx,yy+ch*(7-block)/8f,xx+cw,yy+ch,paint);else canvas.drawText(chars[r],c,1,xx,textY,paint);paint.setFakeBoldText(false);}
  if(enlarge){paint.setTextSize(baseSize);paint.setTextScaleX(1f);}
  if(underline[r][c]){paint.setColor(foreground[r][c]);canvas.drawLine(xx,yy+baseline+2,xx+cw,yy+baseline+2,paint);}
 }
 drawSites(canvas,baseSize);
 boolean single=tuner!=null && tuner.mode!=0 && !profile && !settingsPanel();
 if(single){
  if(!showKeyboard())tuner.draw(canvas,originX+cw,lowerPanelStart()*ch,originX+(cols-1)*cw,rows*ch,ch);
 }else if(!profile){drawCalls(canvas);if(aliasCount>0)drawAliases(canvas);}
 if(menuItems!=null){keyboardKeys.clear();drawPanelMenu(canvas);}else if(showKeyboard())drawKeyboard(canvas);else keyboardKeys.clear();
 if(!profile&&!showKeyboard()&&menuItems==null){
  for(int r=0;r<(single?split:rows);r++){
   if(chars[r][cols-1]!='╯' && r!=split)continue;
   String line=new String(chars[r]);
   String label=r==split && line.contains("Now Playing")?" Sites ":" Profiles ";
   int shortcut=line.indexOf(label);
   if(shortcut>=0 && (label.equals(" Sites ") || new String(chars[split]).contains("2 Sites")))
    outline(canvas,r,shortcut,label.length());
  }
 }
 for(int headerRow=0;headerRow<2;headerRow++){if(profile&&headerRow>0)continue;String header=new String(chars[headerRow]);for(String label:new String[]{" Audio Test "," Testing... "," Settings "}){int start=label.isEmpty()?-1:header.indexOf(label);if(start>=0){outline(canvas,headerRow,start,label.length());}}}
 // Keep the touch targets full size. Scale the artwork toward the outer edges.
 final float buttonScale=getWidth()>getHeight()?.8f:1f;
 inputBox.setEmpty();
 String header=new String(chars[0]),input=inputLabel(header);
 if(!input.isEmpty()){
  int left=header.indexOf(input);
  inputBox.set(originX+(left-2)*cw,0,originX+(left+input.length()+5)*cw,ch*1.32f);
  canvas.save();
  canvas.scale(buttonScale,buttonScale,inputBox.left,inputBox.top);
  drawReceiverButton(canvas,inputBox,input.trim(),baseSize,0);
  canvas.restore();
 }
 int start=recordColumn(),recordRow=recordRow();
 recBox.setEmpty();
 if(!profile&&start>=0){
  recBox.set(originX+(start-5)*cw,recordRow*ch,originX+(start+7)*cw,(recordRow+1.32f)*ch);
  canvas.save();
  canvas.scale(buttonScale,buttonScale,recBox.right,recBox.top);
  drawReceiverButton(canvas,recBox,"Rec",baseSize,foreground[recordRow][start+5]);
  if(recordGesture&&recordEligible&&!recordWasOn&&!recordStarted){
   float fraction=Math.min(1f,(android.os.SystemClock.uptimeMillis()-recordDownAt)/(float)recordHoldMillis);
   paint.setColor(ORANGE);paint.setStrokeWidth(3);
   canvas.drawLine(recBox.left,recBox.bottom-4,recBox.left+recBox.width()*fraction,recBox.bottom-4,paint);
   postInvalidateDelayed(16);
  }
  canvas.restore();
 }
 if(pinchGroup>=0 && !textSizeLocked){
  String label=" "+groups[pinchGroup]+" "+Math.round(100*zoom[pinchGroup])+"% ";
  float width=paint.measureText(label),left=(getWidth()-width)/2;
  paint.setColor(BG);canvas.drawRect(left,ch,left+width,ch*2,paint);
  paint.setColor(ORANGE);canvas.drawText(label,left,ch+baseline,paint);
 }
 if(cursor&&x<cols&&y<rows){if((android.os.SystemClock.uptimeMillis()/500)%2==0){paint.setColor(ORANGE);canvas.drawRect(originX+x*cw,y*ch,originX+x*cw+Math.max(2f,cw*.16f),(y+1)*ch,paint);}postInvalidateDelayed(80);}
 if(choices!=null)choices.draw(canvas);
 if(!notice.isEmpty() && menuItems==null){
  float y=(panelSplit()-2)*ch;
  paint.setColor(BG);canvas.drawRect(originX+cw,y,originX+(cols-1)*cw,y+ch,paint);
  paint.setColor(ORANGE);paint.setTextSize(Math.min(baseSize,(cols-4)*cw*baseSize/paint.measureText(notice)));
  canvas.drawText(notice,originX+2*cw,y+baseline,paint);paint.setTextSize(baseSize);
 }
 }
 // Panel 2 owns app choices and text entry. Panel 1 remains visible.
 private Runnable dismissReplay;
 void setReplayDismiss(Runnable action){dismissReplay=action;}
 private Choices choices;
 private String notice="";
 private final Runnable hideNotice=()->{notice="";invalidate();};
 void notice(String text){
  notice=text;removeCallbacks(hideNotice);postDelayed(hideNotice,3500);invalidate();
 }
 int panelTop(){return Math.round(lowerPanelStart()*ch);}
 private void openChoices(Choices next){
  cancelRecordingHold();recordGesture=false;gearDown=false;
  symbols=shift=false;pressedKey=null;keyboardKeys.clear();
  choices=next;requestFocus();invalidate();
 }
 void list(String title,String[] labels,int selected,java.util.function.IntConsumer action){
  Choices next=new Choices(title,labels);
  next.index=Math.max(0,Math.min(labels.length-1,selected));
  next.select=action;openChoices(next);
 }
 void entry(String title,String initial,boolean numeric,java.util.function.Function<String,String> submit){
  Choices next=new Choices(title,new String[0]);
  next.submit=submit;next.numeric=numeric;next.value=initial;next.pos=initial.length();
  openChoices(next);
 }
 boolean closeChoices(){
  if(choices==null)return false;
  choices=null;keyboardKeys.clear();pressedKey=null;symbols=shift=false;invalidate();return true;
 }
 private final class Choices {
  final String title;
  final String[] labels;
  final Paint font=new Paint(Paint.ANTI_ALIAS_FLAG);
  java.util.function.IntConsumer select;
  java.util.function.Function<String,String> submit;
  int index,first,count,pos,downIndex,downFirst;
  String value="",error="";
  boolean numeric,replace=true,moved;
  float left,right,top,start,pitch,x0,y0;
  Choices(String t,String[] items){title=t;labels=items;font.setTypeface(Typeface.MONOSPACE);}
  void line(Canvas c,String text,float x,float y,float width,int color){
   font.setColor(color);
   int n=font.breakText(text,true,width,null);
   if(n<text.length())text=text.substring(0,Math.max(0,n-1))+"…";
   c.drawText(text,x,y-(font.ascent()+font.descent())/2,font);
  }
  void draw(Canvas c){
   top=panelTop();left=originX+cw;right=originX+(cols-1)*cw;
   float height=getHeight()-top;
   font.setColor(BG);c.drawRect(0,top,getWidth(),getHeight(),font);
   float size=ch*(cols==56?1.03f:.86f);
   font.setTextSize(size);font.setStrokeWidth(2);
   font.setColor(0xff3b7580);font.setStyle(Paint.Style.STROKE);
   c.drawRoundRect(left,top+ch*.8f,right,getHeight()-ch*.5f,cw,cw,font);
   font.setStyle(Paint.Style.FILL);font.setColor(BG);
   c.drawRect(left+cw,top,right-cw,top+ch*1.6f,font);
   line(c,"2 "+title,left+2*cw,top+ch*.8f,right-left-16*cw,ACCENT);
   String back="[Back]";
   line(c,back,right-font.measureText(back)-2*cw,top+ch*.8f,12*cw,ORANGE);
   start=top+ch*2;
   if(submit!=null){
    float y=start+ch;
    font.setColor(0xff192c38);c.drawRect(left+cw,start,right-cw,start+2*ch,font);
    int cap=Math.max(2,(int)((right-left-5*cw)/font.measureText("M")));
    int offset=Math.max(0,pos-cap+1);
    String shown=value.substring(offset);
    line(c,shown,left+2*cw,y,right-left-4*cw,replace?ORANGE:FG);
    if(!replace){
     float x=left+2*cw+font.measureText(value.substring(offset,pos));
     font.setColor(ORANGE);c.drawRect(x,y-.65f*ch,x+3,y+.65f*ch,font);
    }
    font.setTextSize(size*.8f);
    line(c,error.isEmpty()?(numeric?"24 – 1766 MHz":"Enter a name to save this channel"):error,
         left+2*cw,y+1.75f*ch,right-left-4*cw,error.isEmpty()?0xff94aabb:0xffff9278);
    drawKeyboard(c,start+3.6f*ch,getHeight()-ch*.75f,numeric?9:0);
    return;
   }
   if(labels.length==0){
    line(c,"No recordings yet",left+2*cw,start+ch,right-left-4*cw,FG);
    font.setTextSize(size*.85f);
    line(c,"Hold Rec to start. Tap Rec to stop.",left+2*cw,start+3*ch,right-left-4*cw,0xff94aabb);
    return;
   }
   pitch=Math.min(3.25f*ch,Math.max(2*ch,48*getResources().getDisplayMetrics().density));
   count=Math.max(1,(int)((height-4*ch)/pitch));
   first=Math.max(0,Math.min(Math.max(0,labels.length-count),Math.min(index,Math.max(first,index-count+1))));
   for(int i=first;i<Math.min(first+count,labels.length);i++){
    float y=start+(i-first+.5f)*pitch;
    if(i==index){
     font.setColor(0xff192f3b);c.drawRect(left+cw,y-pitch*.47f,right-cw,y+pitch*.47f,font);
     line(c,">",left+1.5f*cw,y,3*cw,ORANGE);
    }
    String label=labels[i];int split=label.indexOf('\t');
    float end=right-4*cw;
    if(split>=0){
     String duration=label.substring(split+1);label=label.substring(0,split);
     end-=font.measureText(duration);
     line(c,duration,end,y,right-end,i==index?ORANGE:0xff94aabb);end-=cw;
    }
    line(c,label,left+4*cw,y,end-left-4*cw,i==index?ACCENT:FG);
   }
   if(first>0)drawArrow(c,right-1.6f*cw,start+pitch*.5f,true);
   if(first+count<labels.length)drawArrow(c,right-1.6f*cw,start+pitch*(count-.5f),false);
   font.setTextSize(size*.78f);
   line(c,(index+1)+" / "+labels.length+"    Tap or Enter to select",left+2*cw,getHeight()-1.4f*ch,right-left-4*cw,0xff94aabb);
  }
  void confirm(){
   if(submit!=null){
    error=submit.apply(value.trim());
    if(error==null)closeChoices();else invalidate();
   }else if(labels.length>0){
    closeChoices();select.accept(index);
   }
  }
  void key(String k){
   if(k.equals("Esc")){closeChoices();return;}
   if(k.equals("Enter")){confirm();return;}
   if(submit==null){
    if(labels.length==0)return;
    if(k.equals("Home"))index=0;
    if(k.equals("End"))index=labels.length-1;
    if(k.equals("Up")||k.equals("Left"))index=Math.max(0,index-1);
    if(k.equals("Down")||k.equals("Right"))index=Math.min(labels.length-1,index+1);
   }else if(k.equals("Shift"))shift=!shift;
   else if(k.equals("123")||k.equals("ABC"))symbols=!symbols;
   else{
    if(k.equals("Left"))pos=Math.max(0,pos-1);
    else if(k.equals("Right"))pos=Math.min(value.length(),pos+1);
    else if(k.equals("Home"))pos=0;
    else if(k.equals("End"))pos=value.length();
    else if(k.equals("Bksp")){
     if(replace){value="";pos=0;}
     else if(pos>0){value=value.substring(0,pos-1)+value.substring(pos);pos--;}
    }else{
     if(k.equals("Space"))k=" ";
     if(k.length()!=1 || (numeric && "0123456789.,".indexOf(k)<0))return;
     if(replace){value="";pos=0;}
     if(value.length()>=80)return;
     if(shift)k=k.toUpperCase(java.util.Locale.ROOT);
     value=value.substring(0,pos)+k+value.substring(pos);pos+=k.length();shift=false;
    }
    replace=false;error="";
   }
   invalidate();
  }
  boolean hardware(int code,KeyEvent e){
   switch(code){
   case KeyEvent.KEYCODE_BACK:case KeyEvent.KEYCODE_ESCAPE:key("Esc");break;
   case KeyEvent.KEYCODE_ENTER:key("Enter");break;
   case KeyEvent.KEYCODE_DEL:key("Bksp");break;
   case KeyEvent.KEYCODE_DPAD_UP:key("Up");break;
   case KeyEvent.KEYCODE_DPAD_DOWN:key("Down");break;
   case KeyEvent.KEYCODE_DPAD_LEFT:key("Left");break;
   case KeyEvent.KEYCODE_DPAD_RIGHT:key("Right");break;
   case KeyEvent.KEYCODE_MOVE_HOME:key("Home");break;
   case KeyEvent.KEYCODE_MOVE_END:key("End");break;
   default:int ch=e.getUnicodeChar();if(ch>=32 && ch<65536)key(String.valueOf((char)ch));
   }
   return true;
  }
  boolean touch(MotionEvent e){
   int action=e.getActionMasked();float x=e.getX(),y=e.getY();
   if(action==MotionEvent.ACTION_DOWN){
    x0=x;y0=y;downIndex=index;downFirst=first;moved=false;
    pressedKey=submit==null?null:keyAt(x,y);invalidate();
   }else if(action==MotionEvent.ACTION_MOVE){
    if(Math.hypot(x-x0,y-y0)>ch*.5f)moved=true;
    if(submit==null && pitch>0 && y0>=start && labels.length>0){
     int delta=Math.round((y0-y)/pitch);
     first=Math.max(0,Math.min(labels.length-count,downFirst+delta));
     index=Math.max(0,Math.min(labels.length-1,downIndex+delta));invalidate();
    }
   }else if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_POINTER_DOWN){
    moved=true;pressedKey=null;invalidate();
   }else if(action==MotionEvent.ACTION_UP){
    Key k=pressedKey;pressedKey=null;invalidate();
    if(x-x0>6*cw && x-x0>Math.abs(y-y0)*1.5f){closeChoices();return true;}
    if(moved)return true;
    if(y<top || x<left || x>right || (y<start && x>right-12*cw)){closeChoices();return true;}
    if(submit!=null){
     Key hit=keyAt(x,y);
     if(k!=null && hit!=null && hit.label.equals(k.label)){queueHaptic("key",1);key(k.label);}
     else if(y<start || (y>=start+2*ch && y<start+3.6f*ch))closeChoices();
    }else if(y>=start && pitch>0){
     int row=(int)((y-start)/pitch);
     if(row<count && first+row<labels.length){index=first+row;confirm();}
    }
   }
   return true;
  }
 }
 private int panelSplit(){return spectrumPanelRows>0?spectrumPanelRows:Math.max(5,(rows-1)/4)+2;}
 private int lowerPanelStart(){return lowerPanelRow>0?lowerPanelRow:panelSplit();}
 boolean editingField(){return profileField>=0;}
 private synchronized boolean settingsPanel(){
  int split=lowerPanelStart();
  return split>=0 && split<rows && new String(chars[split]).contains("2 Settings");
 }
 private boolean inlineEditor(){
  return callTable() && (profileField==0 || profileField==10) && !settingsPanel()
      && new String(chars[callHeader-1]).contains("Now Playing");
 }
 private boolean profileKeyboard(){return showKeyboard()&&profileField<=6&&!settingsPanel()&&!inlineEditor();}
 private float keyboardTop(){return settingsPanel()?ch:(lowerPanelStart()+1)*ch;}
 private float keyboardBottom(){return (settingsPanel()?lowerPanelStart():rows)*ch;}
 private static final String[][] NUMBER_PAD={
  {"7","8","9"},
  {"4","5","6"},
  {"1","2","3"},
  {"-","0",".","Esc"},
  {"Left","Bksp","Enter","Right"}
 };
 boolean previewKeyboard;
 private boolean showKeyboard(){return menuItems==null&&profileField>=0&&(!hardwareKeyboard||previewKeyboard);}
 private void drawKeyboard(Canvas canvas){drawKeyboard(canvas,keyboardTop(),keyboardBottom(),profileField);}
 private void drawKeyboard(Canvas canvas,float top,float bottom,int profileField){float left=originX+cw,right=originX+(cols-1)*cw;paint.setColor(BG);canvas.drawRect(left,top,right,bottom,paint);keyboardKeys.clear();
  if(profileField==10){float old=paint.getTextSize();paint.setTextSize(ch*.9f);String[] choices={"Left","Right","Enter","Esc"};for(int i=0;i<choices.length;i++)drawKey(canvas,choices[i],left+(i%2)*(right-left)/2,top+(i/2)*(bottom-top)/2,(right-left)/2,(bottom-top)/2);paint.setTextSize(old);return;}
  if(profileField>=7){
   float height=(bottom-top)/NUMBER_PAD.length,old=paint.getTextSize();
   paint.setTextSize(Math.min(height*.62f,ch*(cols<100?1.3f:.8f)));
   for(int r=0;r<NUMBER_PAD.length;r++){
    String[] row=NUMBER_PAD[r];
    float width=(right-left)/row.length;
    for(int i=0;i<row.length;i++)drawKey(canvas,row[i],left+i*width,top+r*height,width,height);
   }
   paint.setTextSize(old);return;
  }
  String[][] board=symbols?new String[][]{{"1","2","3","4","5","6","7","8","9","0"},{"@","#","$","%","&","*","(",")","_"},{"Shift","?","!","=","+",":",";","'","\"","Bksp"}}:new String[][]{{"q","w","e","r","t","y","u","i","o","p"},{"a","s","d","f","g","h","j","k","l"},{"Shift","z","x","c","v","b","n","m","Bksp"}};
  float rowHeight=(bottom-top)/4f,oldSize=paint.getTextSize();paint.setTextSize(Math.min(ch*(cols<100?1.3f:.85f),rowHeight*.47f));
  for(int r=0;r<3;r++){float width=(right-left)/board[r].length;for(int i=0;i<board[r].length;i++)drawKey(canvas,board[r][i],left+i*width,top+r*rowHeight,width,rowHeight);}
  String[] actions={symbols&&profileField!=3?"ABC":"123","-","/",".",",","Space",choices!=null?"Left":"Prev",choices!=null?"Enter":profileField==6?"Save":profileField==0&&!new String(chars[0]).contains("Profile Setup")?"Enter":"Next","Esc"};float[] units={1.2f,1,1,1,1,3,1.3f,1.5f,1.2f};float total=0;for(float unit:units)total+=unit;float xx=left;
  for(int i=0;i<actions.length;i++){float width=(right-left)*units[i]/total;drawKey(canvas,actions[i],xx,top+3*rowHeight,width,rowHeight);xx+=width;}paint.setTextSize(oldSize);
 }
 private void drawKey(Canvas canvas,String raw,float xx,float yy,float width,float height){int profileField=choices==null?this.profileField:(choices.numeric?9:0);String label=raw.length()==1&&shift&&!symbols?raw.toUpperCase(java.util.Locale.ROOT):raw;RectF box=new RectF(xx+3,yy+3,xx+width-3,yy+height-3);Key key=new Key(raw,box);keyboardKeys.add(key);boolean selected=pressedKey!=null&&pressedKey.label.equals(raw);paint.setColor(selected?0xff203d49:0xff12212b);canvas.drawRoundRect(box,6,6,paint);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f);paint.setColor(selected?ORANGE:0xff384858);canvas.drawRoundRect(box,6,6,paint);paint.setStyle(Paint.Style.FILL);boolean allowed=profileField>=7?(raw.length()!=1||Character.isDigit(raw.charAt(0))||((profileField==7||profileField==9)&&raw.equals("."))||(profileField==8&&raw.equals("-"))):profileField!=3||raw.length()!=1||Character.isDigit(raw.charAt(0))||raw.equals(".")||raw.equals(",")||raw.equals(" ");paint.setColor(allowed?ACCENT:0xff748596);float textSize=paint.getTextSize(),measured=paint.measureText(label);if(measured>box.width()-12)paint.setTextSize(textSize*(box.width()-12)/measured);Paint.FontMetrics fm=paint.getFontMetrics();canvas.drawText(label,box.centerX()-paint.measureText(label)/2,box.centerY()-(fm.ascent+fm.descent)/2,paint);paint.setTextSize(textSize);}
 private Key keyAt(float px,float py){for(Key key:keyboardKeys)if(key.box.contains(px,py))return key;return null;}
 private void activateKey(Key key){String value=key.label;
  if(profileField>=7&&value.length()==1&&!Character.isDigit(value.charAt(0))&&!((profileField==7||profileField==9)&&value.equals("."))&&!(profileField==8&&value.equals("-")))return;
  if(value.equals("Shift")){shift=!shift;queueHaptic("key",1);invalidate();return;}
  if(value.equals("123")||value.equals("ABC")){symbols=profileField==3||!symbols;queueHaptic("key",1);invalidate();return;}
  String text=value.equals("Enter")?"\r":value.equals("Left")?"\033[D":value.equals("Right")?"\033[C":value.equals("Bksp")?"\177":value.equals("Space")?" ":value.equals("Prev")?"\033[Z":value.equals("Next")||value.equals("Save")?"\r":value.equals("Esc")?"\033":shift&&!symbols?value.toUpperCase(java.util.Locale.ROOT):value;
  if(profileField==3&&text.length()==1&&text.charAt(0)>=32&&text.charAt(0)<=126&&!Character.isDigit(text.charAt(0))&&text.charAt(0)!='.'&&text.charAt(0)!=','&&text.charAt(0)!=' ')return;
  send(text);if(profileField!=3||text.length()!=1||text.charAt(0)==27||text.charAt(0)=='\r')queueHaptic("key",1);if(shift&&!symbols){shift=false;invalidate();}
 }
 private String volumeLabel(String header){int start=header.indexOf(" Volume ");if(start<0)return "";int end=header.indexOf('%',start);if(end<0)return "";end+=2;if(end<header.length()&&header.charAt(end)=='M')end+=2;return header.substring(start,Math.min(header.length(),end));}
 private String inputLabel(String header){int start=header.indexOf(" Input /");if(start<0)return "";int end=header.indexOf('─',start);return header.substring(start,end<0?header.length()-1:end);}
 private synchronized int volumeValue(){String header="";for(int r=0;r<Math.min(5,rows);r++)if(new String(chars[r]).contains(" Volume "))header=new String(chars[r]);int start=header.indexOf(" Volume "),end=start<0?-1:header.indexOf('%',start);try{return start<0||end<0?-1:Integer.parseInt(header.substring(start+8,end));}catch(NumberFormatException e){return -1;}}
 private synchronized int receiverSettingAt(float px,float py){
  int row=(int)(py/ch),col=(int)((px-originX)/cw),split=panelSplit();
  if(px<originX||row<1||row>=split||row>=rows)return -1;
  String line=new String(chars[row]);
  int rate=line.indexOf("Sample rate:");
  if(rate>=0 && col>=rate-1 && col<cols-1)return 3;
  return -1;
 }
 private synchronized int recordRow(){for(int r=0;r<Math.min(rows,2);r++)if(new String(chars[r]).contains(" Rec . "))return r;return 0;}
 private synchronized int recordColumn(){return rows>0?new String(chars[recordRow()]).indexOf(" Rec . "):-1;}
 private synchronized boolean recordingEnabled(){return nativeRecording;}
 // Bind a gesture to its initial control, even when the finger leaves the header.
 private int headerColumn=-1,headerRow;
 private synchronized boolean headerGesture(MotionEvent e){
  int action=e.getActionMasked();
  if(action==MotionEvent.ACTION_DOWN){
   headerColumn=-1;
   int row=(int)(e.getY()/ch),col=(int)((e.getX()-originX)/cw);
   if(menuItems!=null || !callTable() || row!=callHeader-1 || col<filterStart || col>=cols-1 ||
      !new String(chars[row]).contains("Now Playing") || (tuner!=null && tuner.mode!=0))return false;
   cancelRecordingHold();
   headerColumn=col;headerRow=row;
   downX=e.getX();downY=e.getY();requestFocus();
   return true;
  }
  if(headerColumn<0)return false;
  if(action==MotionEvent.ACTION_UP && callTable() && headerRow==callHeader-1){
   float dx=e.getX()-downX,dy=e.getY()-downY;
   float distance=Math.max(Math.abs(dx),Math.abs(dy));
   int slop=android.view.ViewConfiguration.get(getContext()).getScaledTouchSlop();
   int button=0;
   if(distance>slop){
    if(distance<Math.max(2*slop,ch*.9f)){headerColumn=-1;return true;}
    button=(Math.abs(dx)>Math.abs(dy)?dx:-dy)>0?66:67;
   }
   send("\033[<"+button+";"+(headerColumn+1)+";"+(headerRow+1)+"M");
   if(button==0)performClick();
  }
  if(action!=MotionEvent.ACTION_MOVE)headerColumn=-1;
  return true;
 }
 private boolean gearDown;
 private synchronized boolean gearAt(float px,float py){
  int row=panelSplit()-1;
  return cols>=7 && row>=0 && row<rows && chars[row][cols-5]=='⚙' && (int)(py/ch)==row &&
         px>=originX+(cols-8)*cw && px<originX+(cols-1)*cw;
 }
 private synchronized boolean onRecorder(float px,float py){return profileField<0 && menuItems==null && recBox.contains(px,py);}
 private void clickRecorder(){send("\033[95~");}
 void cancelRecordingHold(){removeCallbacks(recordHold);recordEligible=false;tracking=false;dragMode=0;oskGesture=false;pressedKey=null;removeCallbacks(pulse);haptics.clear();pulsePosted=false;postInvalidate();}
 private void updateHardwareKeyboard(){boolean detected=false;for(int id:InputDevice.getDeviceIds()){InputDevice device=InputDevice.getDevice(id);if(id>=0&&device!=null&&!device.isVirtual()&&device.getKeyboardType()==InputDevice.KEYBOARD_TYPE_ALPHABETIC){detected=true;break;}}boolean changed=hardwareKeyboard!=detected;hardwareKeyboard=detected;if(changed)cancelRecordingHold();invalidate();}
 @Override protected void onAttachedToWindow(){super.onAttachedToWindow();inputs.registerInputDeviceListener(this,new Handler(Looper.getMainLooper()));updateHardwareKeyboard();}
 @Override public void onInputDeviceAdded(int id){updateHardwareKeyboard();}
 @Override public void onInputDeviceChanged(int id){updateHardwareKeyboard();}
 @Override public void onInputDeviceRemoved(int id){updateHardwareKeyboard();}
 @Override public void onWindowFocusChanged(boolean focus){super.onWindowFocusChanged(focus);if(!focus)cancelRecordingHold();else updateHardwareKeyboard();}
 @Override protected void onDetachedFromWindow(){cancelRecordingHold();inputs.unregisterInputDeviceListener(this);super.onDetachedFromWindow();}
 private synchronized boolean nativePanelMenu(){String header=new String(chars[0]);return header.contains("1 Profiles")||header.contains("1 Profile Setup")||settingsPanel();}
 private void liveDrag(float px,float py){if(!tracking||cursor||profileField>=0)return;float dx=px-downX,dy=py-downY,density=getResources().getDisplayMetrics().density;
  if(dragMode==0 && Math.abs(dy)>12*density && Math.abs(dy)>Math.abs(dx)*1.4f){
   if(downSetting>=0)dragMode=2;
   else if(graphStart&&startVolume>=0)dragMode=1;
   else if(downY>=lowerPanelStart()*ch || (downY>=ch && downY<panelSplit()*ch && nativePanelMenu()))dragMode=3;
  }
  if(dragMode==1){int target=Math.max(0,Math.min(100,startVolume+(int)(-dy/(8*density))));if(target!=lastVolume){lastVolume=target;send("\033[92;"+target+"~");}}
  else if(dragMode==2||dragMode==3){int notch=Math.max(-32,Math.min(32,(int)(-dy/(32*density)))),delta=notch-lastNotch;if(delta==0)return;lastNotch=notch;
   if(dragMode==2){while(delta!=0){int n=Math.max(-8,Math.min(8,delta));send("\033[91;"+downSetting+";"+n+"~");delta-=n;}}
   else{int col=Math.max(1,Math.min(cols,(int)((downX-originX)/cw)+1)),row=Math.max(1,Math.min(rows,(int)(downY/ch)+1));for(int i=0;i<Math.abs(delta);i++)send("\033[<"+(delta>0?65:64)+";"+col+";"+row+"M");}
  }
 }
 @Override public boolean onTouchEvent(MotionEvent event){
  if(dismissReplay!=null){
   if(event.getActionMasked()==MotionEvent.ACTION_UP)dismissReplay.run();
   return true;
  }
  if(choices!=null)return choices.touch(event);if(pinch(event)){headerColumn=-1;return true;}if(headerGesture(event))return true;int action=event.getActionMasked();float px=event.getX(),py=event.getY();
  if(action==MotionEvent.ACTION_DOWN)gearDown=menuItems==null && profileField<0 && gearAt(px,py);
  if(gearDown){
   if(action==MotionEvent.ACTION_UP && gearAt(px,py))send("\033[20~");
   if(action!=MotionEvent.ACTION_MOVE && action!=MotionEvent.ACTION_DOWN)gearDown=false;
   return true;
  }
  if(menuItems==null && tuner!=null && tuner.mode!=0 && !settingsPanel() && !showKeyboard() && profileField==-2 &&
     tuner.touch(event,lowerPanelStart()*ch,nativePanelMenu()))return true;
  if(menuItems!=null&&action==MotionEvent.ACTION_DOWN){menuDownY=py;menuDownX=px;menuDownSelection=menuSelected;menuDragged=false;cancelRecordingHold();recordGesture=false;}
  if(menuItems!=null){
   if(action==MotionEvent.ACTION_POINTER_DOWN)menuDragged=true;
   if(action==MotionEvent.ACTION_MOVE || action==MotionEvent.ACTION_UP){
    float travel=Math.abs(px-menuDownX)>Math.abs(py-menuDownY)?(menuDownX-px)*ch/Math.max(ch,tilePitch*.6f):py-menuDownY;
    if(Math.abs(travel)>ch*.35f)menuDragged=true;
    if(menuDragged){
     int target=menuDownSelection+Math.round(travel/ch);
     menuSelected=Math.max(0,Math.min(menuItems.length-1,target));
     invalidate();
    }else if(action==MotionEvent.ACTION_UP){
     for(int i=0;i<menuBoxes.size();i++)if(menuBoxes.get(i).contains(px,py)){
      chooseMenu(menuScroll+i);
      return true;
     }
     dismissPanelMenu();
    }
   }
   return true;
  }
  if(action==MotionEvent.ACTION_DOWN){cancelRecordingHold();recordGesture=false;requestFocus();downX=px;downY=py;tracking=true;downSetting=receiverSettingAt(px,py);startVolume=volumeValue();lastVolume=startVolume;lastNotch=0;SpectrumFrame graph=spectrumFrame;graphStart=graph!=null&&graph.cols==cols&&graph.rows==rows&&py>=graph.top*ch&&py<graph.bottom*ch&&px>=originX+2*cw&&px<originX+(cols-2)*cw;
   if(showKeyboard()&&py>=keyboardTop()&&py<keyboardBottom()&&px>=originX+cw&&px<originX+(cols-1)*cw){pressedKey=keyAt(px,py);oskGesture=true;invalidate();return true;}
   if(onRecorder(px,py)){recordGesture=true;recordEligible=true;recordWasOn=recordingEnabled();recordStarted=false;recordDownAt=android.os.SystemClock.uptimeMillis();if(!recordWasOn)postDelayed(recordHold,recordHoldMillis);invalidate();}return true;}
  if(oskGesture){if(action==MotionEvent.ACTION_MOVE){pressedKey=keyAt(px,py);invalidate();}if(action==MotionEvent.ACTION_UP){Key key=keyAt(px,py);oskGesture=false;pressedKey=null;tracking=false;if(key!=null&&showKeyboard())activateKey(key);invalidate();performClick();}if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_POINTER_DOWN)cancelRecordingHold();return true;}
  if(recordGesture){if(action==MotionEvent.ACTION_MOVE&&!onRecorder(px,py))cancelRecordingHold();if(action==MotionEvent.ACTION_POINTER_DOWN||action==MotionEvent.ACTION_CANCEL)cancelRecordingHold();if(action==MotionEvent.ACTION_UP){boolean stop=recordEligible&&recordWasOn&&!recordStarted&&onRecorder(px,py)&&recordingEnabled();boolean hint=recordEligible&&!recordStarted&&!recordWasOn&&onRecorder(px,py);
   cancelRecordingHold();recordGesture=false;
   if(hint)notice("Hold Rec to start recording");
   if(stop)clickRecorder();performClick();}if(action==MotionEvent.ACTION_CANCEL)recordGesture=false;return true;}
  if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_POINTER_DOWN){cancelRecordingHold();return true;}
  if(action==MotionEvent.ACTION_MOVE){liveDrag(px,py);return true;}
  if(action==MotionEvent.ACTION_UP){if(!tracking)return true;liveDrag(px,py);tracking=false;if(dragMode!=0){dragMode=0;return true;}float dx=px-downX,dy=py-downY,density=getResources().getDisplayMetrics().density,split=lowerPanelStart()*ch;
   if(dx>48*density && dx>Math.abs(dy)*1.4f && (profilePanel() || settingsPanel() || new String(chars[0]).contains("1 Profile Setup"))){
    send("\033");return true;
   }
   if(downY>=split&&py>=split&&Math.abs(dx)>48*density&&Math.abs(dx)>Math.abs(dy)*1.4f){send(dx<0?"\033[99C":"\033[99D");return true;}
   if(Math.abs(dx)>12*density||Math.abs(dy)>12*density)return true;
   int col=(int)((px-originX)/cw)+1,displayRow=(int)(py/ch),row=siteTouchRow(aliasTouchRow(col-1,py,displayRow),py)+1;if(profileKeyboard()&&!profileInPanel1&&displayRow>=1&&displayRow<lowerPanelStart()+1)row+=lowerPanelStart()-1;
   if(!cursor&&profileField==-2&&inputBox.contains(px,py)&&inputAction!=null){inputAction.run();return true;}
   if(px>=originX&&col>0&&col<=cols&&row>0&&row<=rows){send("\033[<0;"+col+";"+row+"M");send("\033[<0;"+col+";"+row+"m");}performClick();return true;
  }return true;
 }
 synchronized String debugState(){JSONObject state=new JSONObject();try{int[] screen=new int[2];getLocationOnScreen(screen);if(tuner!=null)tuner.debug(state);
 JSONArray boxes=new JSONArray();for(RectF r:menuBoxes)boxes.put(new JSONArray(new float[]{r.left,r.top,r.right,r.bottom}));state.put("tiles",boxes).put("replayOpen",dismissReplay!=null);
 if(choices!=null)state.put("panelTitle",choices.title).put("panelIndex",choices.index).put("panelFirst",choices.first)
   .put("panelStart",choices.start).put("panelPitch",choices.pitch).put("panelError",choices.error).put("panelCount",choices.labels.length);
 for(int i=0;i<groups.length;i++)state.put(groups[i]+"Zoom",zoom[i]);
 state.put("screenX",screen[0]).put("screenY",screen[1]).put("windowFocus",hasWindowFocus()).put("headerText",new String(chars[0])).put("inputForeground",foreground[0][Math.min(9,cols-1)]).put("inputBackground",background[0][Math.min(9,cols-1)]).put("tracking",tracking).put("cols",cols).put("rows",rows).put("cw",cw).put("ch",ch).put("originX",originX).put("inputMenu",menuItems!=null).put("menuTitle",menuTitle).put("recording",nativeRecording).put("recLeft",recBox.left).put("recTop",recBox.top).put("recRight",recBox.right).put("recBottom",recBox.bottom).put("menuScroll",menuScroll).put("menuSelected",menuSelected).put("menuScroll",menuScroll).put("menuVisible",menuBoxes.size()).put("menuItems",menuItems==null?new JSONArray():new JSONArray(Arrays.asList(menuItems))).put("drawFrames",drawFrames).put("elapsedRealtimeNanos",android.os.SystemClock.elapsedRealtimeNanos()).put("spectrumPanelRows",panelSplit()).put("lowerPanelRow",lowerPanelStart()).put("spectrumFrames",spectrumFrames).put("spectrumPoints",spectrumFrame==null?0:spectrumFrame.levels.length).put("spectrumTop",spectrumFrame==null?0:spectrumFrame.top*ch).put("spectrumBottom",spectrumFrame==null?0:spectrumFrame.bottom*ch).put("profileField",profileField).put("profileInPanel1",profileInPanel1).put("callRowHeight",callRowHeight()).put("aliasRowHeight",aliasRowHeight()).put("dashboardTextSize",dashboardTextSize(paint.getTextSize())).put("baseTextSize",paint.getTextSize()).put("aliasFontTop",aliasFontTop).put("aliasFontBottom",aliasFontBottom).put("hardwareKeyboard",hardwareKeyboard).put("oskVisible",showKeyboard()).put("profileKeyboardBottom",profileKeyboard()).put("keyboardTop",keyboardTop()).put("keyboardBottom",keyboardBottom()).put("dragMode",dragMode).put("tickRequests",tickRequests).put("startRequests",startRequests).put("stopRequests",stopRequests).put("keyRequests",keyRequests).put("hapticAccepted",hapticAccepted);JSONArray list=new JSONArray();for(Key key:keyboardKeys){JSONObject k=new JSONObject();k.put("label",key.label).put("left",key.box.left).put("top",key.box.top).put("right",key.box.right).put("bottom",key.box.bottom);list.put(k);}state.put("keys",list);}catch(Exception ignored){}return state.toString();}
 @Override public boolean performClick(){super.performClick();return true;}
 @Override public boolean onCheckIsTextEditor(){return false;}
 @Override public boolean onKeyDown(int code,KeyEvent event){
  if(code==KeyEvent.KEYCODE_NUMPAD_ENTER || code==KeyEvent.KEYCODE_DPAD_CENTER)code=KeyEvent.KEYCODE_ENTER;
  if(code==KeyEvent.KEYCODE_ENTER && event.getRepeatCount()>0)return true;
  if(choices!=null)return choices.hardware(code,event);
  if(menuItems!=null){if(code==KeyEvent.KEYCODE_ESCAPE||code==KeyEvent.KEYCODE_BACK){dismissPanelMenu();return true;}if(code==KeyEvent.KEYCODE_DPAD_LEFT)code=KeyEvent.KEYCODE_DPAD_UP;if(code==KeyEvent.KEYCODE_DPAD_RIGHT)code=KeyEvent.KEYCODE_DPAD_DOWN;if(code==KeyEvent.KEYCODE_DPAD_UP||code==KeyEvent.KEYCODE_DPAD_DOWN){menuSelected=Math.max(0,Math.min(menuItems.length-1,menuSelected+(code==KeyEvent.KEYCODE_DPAD_UP?-1:1)));invalidate();return true;}if(code==KeyEvent.KEYCODE_MOVE_HOME||code==KeyEvent.KEYCODE_MOVE_END){menuSelected=code==KeyEvent.KEYCODE_MOVE_HOME?0:menuItems.length-1;invalidate();return true;}if(code==KeyEvent.KEYCODE_ENTER||code==KeyEvent.KEYCODE_SPACE){chooseMenu(menuSelected);return true;}return true;}if(tuner!=null && tuner.mode!=0 && profileField==-2 && !nativePanelMenu() && tuner.key(code))return true;String value=null;switch(code){case KeyEvent.KEYCODE_DPAD_LEFT:value="\033[D";break;case KeyEvent.KEYCODE_DPAD_RIGHT:value="\033[C";break;case KeyEvent.KEYCODE_DPAD_UP:value="\033[A";break;case KeyEvent.KEYCODE_DPAD_DOWN:value="\033[B";break;case KeyEvent.KEYCODE_ENTER:value="\r";break;case KeyEvent.KEYCODE_ESCAPE:value="\033";break;case KeyEvent.KEYCODE_DEL:value="\177";break;case KeyEvent.KEYCODE_FORWARD_DEL:value="\033[3~";break;case KeyEvent.KEYCODE_TAB:value=event.isShiftPressed()?"\033[Z":"\t";break;case KeyEvent.KEYCODE_MOVE_HOME:value="\033[H";break;case KeyEvent.KEYCODE_MOVE_END:value="\033[F";break;case KeyEvent.KEYCODE_F9:value="\033[20~";break;case KeyEvent.KEYCODE_F10:value="\033[21~";break;default:int character=event.getUnicodeChar();if(character>=32)value=new String(Character.toChars(character));}
  if(value!=null){send(value);return true;}return super.onKeyDown(code,event);
 }
}
