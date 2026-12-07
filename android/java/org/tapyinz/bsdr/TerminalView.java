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
 private int aliasFontTop=0,aliasFontBottom=0;
 private int escape=0;private final StringBuilder sequence=new StringBuilder();
 private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
 private final Paint spectrumPaint=new Paint(Paint.ANTI_ALIAS_FLAG);
 private final Path spectrumLine=new Path(),spectrumFill=new Path();
 private static final class SpectrumFrame {final int cols,rows,top,bottom;final float[] levels;SpectrumFrame(int c,int r,int t,int b,float[] v){cols=c;rows=r;top=t;bottom=b;levels=v;}}
 private volatile SpectrumFrame spectrumFrame;
 private int callHeader,callBottom,callEdge,callCount,callCols,callRows;
 private boolean callTable(){return callCols==cols&&callRows==rows&&callHeader>0&&callBottom>callHeader&&callEdge>31;}
 private void drawCalls(Canvas canvas){if(!callTable())return;float old=paint.getTextSize(),height=Math.min(2.2f*ch,(callBottom-callHeader)*ch/(callCount+1f));int[] starts={2,13,24,31},ends={12,24,31,callEdge};String[] labels={"STATUS","FREQ MHz","TGID","NAME"};
  for(int row=0;row<=callCount;row++){int source=callHeader+row;float top=callHeader*ch+row*height;paint.setColor(row==0?BG:background[source][1]);canvas.drawRect(originX+cw,top,originX+callEdge*cw,top+height,paint);
   for(int col=0;col<4;col++){paint.setTextScaleX(1f);String text=row==0?labels[col]:new String(chars[source],starts[col],ends[col]-starts[col]).trim();float left=originX+starts[col]*cw,width=(ends[col]-starts[col])*cw-cw*.35f;paint.setTextSize(Math.min(old*(row==0?1.0f:1.08f),height*.75f));paint.setFakeBoldText(row==0||col==0);paint.setColor(row==0?0xff748596:foreground[source][starts[col]]);if(row>0&&col==0){paint.setColor(background[source][2]);canvas.drawRect(left,top,left+width,top+height,paint);paint.setColor(foreground[source][2]);}if(paint.measureText(text)>width)paint.setTextScaleX(width/paint.measureText(text)*.99f);Paint.FontMetrics fm=paint.getFontMetrics();canvas.drawText(text,left,top+(height-fm.ascent-fm.descent)/2,paint);}
  }paint.setTextScaleX(1f);if(callCount==0){paint.setTextSize(old);paint.setColor(0xff748596);canvas.drawText(new String(chars[Math.min(rows-1,callHeader+2)]).trim(),originX+3*cw,(callHeader+2)*ch+baseline,paint);}paint.setTextSize(old);paint.setFakeBoldText(false);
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
 private boolean tracking=false,graphStart=false,recordGesture=false,recordEligible=false,recordWasOn=false,recordStarted=false,recordKeyGesture=false;
 private long recordDownAt;
 private final long recordHoldMillis=Math.max(500,android.view.ViewConfiguration.getLongPressTimeout());
 private volatile boolean hardwareKeyboard=false;
 private final InputManager inputs;
 private Runnable inputAction;
 private volatile boolean nativeRecording=false;
 private final RectF menuRecBox=new RectF();
 private int menuScroll=0;private float menuDownY;private int menuDownScroll;
 private String menuTitle="";private String[] menuItems;private int menuSelected=0;private java.util.function.IntConsumer menuAction;
 private final ArrayList<RectF> menuBoxes=new ArrayList<>();
 void showPanelMenu(String title,String[] items,java.util.function.IntConsumer action){cancelRecordingHold();recordGesture=false;recordKeyGesture=false;menuTitle=title;menuItems=items.clone();menuSelected=0;menuScroll=0;menuAction=action;send("\033[93;1~");invalidate();}
 boolean dismissPanelMenu(){if(menuItems==null)return false;cancelRecordingHold();recordGesture=false;recordKeyGesture=false;menuItems=null;menuBoxes.clear();menuRecBox.setEmpty();menuAction=null;send("\033[93;0~");invalidate();return true;}
 private boolean inputRecMenu(){return menuItems!=null&&menuTitle.equals("Input sources")&&menuItems.length>0&&menuItems[0].equals("Rec");}
 private void chooseMenu(int index){if(inputRecMenu()&&index==0){if(recordingEnabled())clickRecorder();return;}java.util.function.IntConsumer action=menuAction;dismissPanelMenu();if(action!=null)action.accept(index);}
 private void drawPanelMenu(Canvas canvas){float left=originX+cw,right=originX+(cols-1)*cw,top=ch,bottom=(panelSplit()-1)*ch;paint.setColor(BG);canvas.drawRect(left,top,right,bottom+ch,paint);paint.setColor(foreground[panelSplit()-1][0]);paint.setStrokeWidth(1.5f);canvas.drawLine(left,bottom+ch*.5f,right,bottom+ch*.5f,paint);menuBoxes.clear();menuRecBox.setEmpty();float old=paint.getTextSize();boolean compact=panelSplit()<8;float listTop=compact?top:top+ch*1.5f,itemHeight=compact?ch:ch*1.1f;int visible=Math.max(1,(int)((bottom-listTop)/itemHeight));menuScroll=Math.max(0,Math.min(menuScroll,Math.max(0,menuItems.length-visible)));if(menuSelected<menuScroll)menuScroll=menuSelected;if(menuSelected>=menuScroll+visible)menuScroll=menuSelected-visible+1;
  if(!compact){paint.setColor(ORANGE);paint.setTextSize(ch*.64f);canvas.drawText(menuTitle,left+cw,top+ch,paint);}paint.setTextSize(ch*.62f);
  for(int i=menuScroll;i<Math.min(menuItems.length,menuScroll+visible);i++){RectF box=new RectF(left+cw,listTop+(i-menuScroll)*itemHeight,right-cw,listTop+(i-menuScroll+1)*itemHeight-3);menuBoxes.add(box);paint.setColor(i==menuSelected?0xff203d49:0xff12212b);canvas.drawRoundRect(box,5,5,paint);paint.setStyle(Paint.Style.STROKE);paint.setColor(i==menuSelected?ORANGE:0xff384858);canvas.drawRoundRect(box,5,5,paint);paint.setStyle(Paint.Style.FILL);paint.setColor(ACCENT);String title=menuItems[i];if(i==0&&inputRecMenu()){menuRecBox.set(box);title=nativeRecording?"Rec / recording / tap to stop":"Rec / hold to start";}float size=paint.getTextSize();if(paint.measureText(title)>box.width()-2*cw)paint.setTextSize(size*(box.width()-2*cw)/paint.measureText(title));canvas.drawText(title,box.left+cw,box.centerY()+paint.getTextSize()*.3f,paint);paint.setTextSize(size);if(i==0&&inputRecMenu()){paint.setColor(nativeRecording?0xffe65d65:0xff748596);canvas.drawCircle(box.right-cw,box.centerY(),Math.max(3,cw*.3f),paint);if(recordGesture&&recordEligible&&!recordWasOn&&!recordStarted){float progress=Math.min(1f,(android.os.SystemClock.uptimeMillis()-recordDownAt)/(float)recordHoldMillis);paint.setColor(ORANGE);paint.setStrokeWidth(3);canvas.drawLine(box.left,box.bottom-3,box.left+box.width()*progress,box.bottom-3,paint);postInvalidateDelayed(16);}}}
  paint.setTextSize(old);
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
 TerminalView(Context context){super(context);inputs=(InputManager)context.getSystemService(Context.INPUT_SERVICE);setFocusable(true);setFocusableInTouchMode(true);setHapticFeedbackEnabled(true);paint.setTypeface(Typeface.MONOSPACE);reset();setContentDescription("BSDR terminal. Swipe graph for volume, settings vertically, lists to scroll. Hold Rec to start; tap to stop.");}
 void setInputAction(Runnable action){inputAction=action;}
 synchronized void reset(){cancelRecordingHold();recordGesture=false;recordKeyGesture=false;nativeRecording=false;menuRecBox.setEmpty();requestedRedraw=false;canvasGeneration++;x=y=0;fg=FG;bg=BG;strong=line=cursor=false;escape=0;sequence.setLength(0);profileField=-2;profileInPanel1=false;aliasFontTop=aliasFontBottom=0;spectrumPanelRows=0;lowerPanelRow=0;spectrumFrame=null;symbols=shift=false;chars=new char[rows][cols];foreground=new int[rows][cols];background=new int[rows][cols];bold=new boolean[rows][cols];underline=new boolean[rows][cols];clear();postInvalidate();}
 private void clear(){for(int r=0;r<rows;r++){Arrays.fill(chars[r],' ');Arrays.fill(foreground[r],FG);Arrays.fill(background[r],BG);Arrays.fill(bold[r],false);Arrays.fill(underline[r],false);}}
 synchronized String snapshot(){StringBuilder out=new StringBuilder();for(char[] row:chars)out.append(row).append("\n");return out.toString();}
 void send(String value){Native.write(value.getBytes(StandardCharsets.UTF_8));}
 private void queueHaptic(String kind,int count){if(!hasWindowFocus())return;if(kind.equals("start")||kind.equals("stop")){haptics.clear();removeCallbacks(pulse);pulsePosted=false;}for(int i=0;i<count&&haptics.size()<4;i++)haptics.add(kind);if(!pulsePosted&&!haptics.isEmpty()){pulsePosted=true;post(pulse);}}
 private void osc(String value){String[] parts=value.split(";",-1);if(parts.length<3||!parts[0].equals("777"))return;
  try{if(parts[1].equals("layout")&&(parts.length==5||parts.length==6)){int c=Integer.parseInt(parts[2]),r=Integer.parseInt(parts[3]),split=Integer.parseInt(parts[4]);if(c==cols&&r==rows&&split>0&&split<rows-1){int lower=parts.length==6?Integer.parseInt(parts[5]):split;if(lower<split||lower>=rows-1)return;spectrumPanelRows=split;lowerPanelRow=lower;if(!requestedRedraw){requestedRedraw=true;int generation=canvasGeneration;postDelayed(()->{if(generation==canvasGeneration)send("\033[94~");},100);}postInvalidate();}}
   else if(parts[1].equals("recording")&&parts.length==3){nativeRecording=parts[2].equals("1");postInvalidate();}
   else if(parts[1].equals("aliases")&&parts.length==4){aliasFontTop=Integer.parseInt(parts[2]);aliasFontBottom=Integer.parseInt(parts[3]);if(aliasFontTop<0||aliasFontBottom>=rows||aliasFontBottom<aliasFontTop)aliasFontTop=aliasFontBottom=0;}
   else if(parts[1].equals("calls")&&parts.length==8){callCols=Integer.parseInt(parts[2]);callRows=Integer.parseInt(parts[3]);callHeader=Integer.parseInt(parts[4]);callBottom=Integer.parseInt(parts[5]);callEdge=Integer.parseInt(parts[6]);callCount=Integer.parseInt(parts[7]);if(callHeader<0||callBottom>=rows||callEdge>=cols||callCount<0||callHeader+callCount>=rows)callHeader=0;}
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
 @Override protected synchronized void onDraw(Canvas canvas){drawFrames++;canvas.drawColor(BG);boolean profile=profileKeyboard();int split=lowerPanelStart();if(!profile&&!showKeyboard()&&menuItems==null)drawSpectrum(canvas);for(int r=0;r<rows;r++)for(int c=0;c<cols;c++){
  if(profile&&r>0&&(profileInPanel1?r>=split:r<split||r==rows-1))continue;
  if(!profile&&callTable()&&r>=callHeader&&r<callBottom&&c>=1&&c<callEdge)continue;
  int displayRow=profile&&!profileInPanel1&&r>=split?r-split+1:r;
  float xx=originX+c*cw,yy=originY+displayRow*ch;if(background[r][c]!=BG){paint.setColor(background[r][c]);canvas.drawRect(xx,yy,xx+cw+.2f,yy+ch+.2f,paint);}
  float cellSize=paint.getTextSize();boolean biggerAlias=r>=aliasFontTop&&r<aliasFontBottom&&aliasFontBottom>0;if(biggerAlias){paint.setTextSize(cellSize*1.06f);paint.setTextScaleX(1/1.06f);}
  if(chars[r][c]!=' '){paint.setColor(foreground[r][c]);paint.setFakeBoldText(bold[r][c]);int block="▁▂▃▄▅▆▇█".indexOf(chars[r][c]);if(block>=0)canvas.drawRect(xx,yy+ch*(7-block)/8f,xx+cw,yy+ch,paint);else canvas.drawText(chars[r],c,1,xx,yy+baseline,paint);paint.setFakeBoldText(false);}
  paint.setTextSize(cellSize);paint.setTextScaleX(1f);
  if(underline[r][c]){paint.setColor(foreground[r][c]);canvas.drawLine(xx,yy+baseline+2,xx+cw,yy+baseline+2,paint);}
 }
 if(!profile)drawCalls(canvas);
 if(menuItems!=null){keyboardKeys.clear();drawPanelMenu(canvas);}else if(showKeyboard())drawKeyboard(canvas);else keyboardKeys.clear();
 for(int headerRow=0;headerRow<2;headerRow++){if(profile&&headerRow>0)continue;String header=new String(chars[headerRow]);for(String label:new String[]{" Audio Test "," Testing... "," Settings ",inputLabel(header)}){int start=label.isEmpty()?-1:header.indexOf(label);if(start>=0){paint.setColor(ORANGE);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(Math.max(1.5f,cw*.09f));canvas.drawRoundRect(originX+start*cw+1,headerRow*ch+1,originX+(start+label.length())*cw-1,(headerRow+1)*ch-1,3,3,paint);paint.setStyle(Paint.Style.FILL);}}}
 int start=recordColumn(),recordRow=recordRow();if(!profile&&start>=0){int dot=start+5;paint.setColor(BG);canvas.drawRect(originX+dot*cw,recordRow*ch+2,originX+(dot+1)*cw,(recordRow+1)*ch-2,paint);paint.setColor(foreground[recordRow][dot]);canvas.drawCircle(originX+(dot+.5f)*cw,(recordRow+.5f)*ch,Math.max(3,cw*.3f),paint);}
 if(!profile&&recordGesture&&recordEligible&&!recordWasOn&&!recordStarted&&start>=0){float fraction=Math.min(1f,(android.os.SystemClock.uptimeMillis()-recordDownAt)/(float)recordHoldMillis);paint.setColor(ORANGE);paint.setStrokeWidth(3);canvas.drawLine(originX+start*cw,(recordRow+1)*ch-4,originX+(start+7*fraction)*cw,(recordRow+1)*ch-4,paint);postInvalidateDelayed(16);}
 if(cursor&&x<cols&&y<rows){if((android.os.SystemClock.uptimeMillis()/500)%2==0){paint.setColor(ORANGE);canvas.drawRect(originX+x*cw,y*ch,originX+x*cw+Math.max(2f,cw*.16f),(y+1)*ch,paint);}postInvalidateDelayed(80);}
 }
 private int panelSplit(){return spectrumPanelRows>0?spectrumPanelRows:Math.max(5,(rows-1)/4);}
 private int lowerPanelStart(){return lowerPanelRow>0?lowerPanelRow:panelSplit();}
 private boolean profileKeyboard(){return showKeyboard()&&profileField<=6;}
 private float keyboardTop(){return (lowerPanelStart()+1)*ch;}
 private float keyboardBottom(){return rows*ch;}
 private boolean showKeyboard(){return menuItems==null&&profileField>=0&&!hardwareKeyboard;}
 private void drawKeyboard(Canvas canvas){float left=originX+cw,right=originX+(cols-1)*cw,top=keyboardTop(),bottom=keyboardBottom();paint.setColor(BG);canvas.drawRect(left,top,right,bottom,paint);keyboardKeys.clear();
  if(profileField==10){float old=paint.getTextSize();paint.setTextSize(ch*.9f);String[] choices={"Left","Right","Enter","Esc"};for(int i=0;i<choices.length;i++)drawKey(canvas,choices[i],left+(i%2)*(right-left)/2,top+(i/2)*(bottom-top)/2,(right-left)/2,(bottom-top)/2);paint.setTextSize(old);return;}
  if(profileField>=7){String[][] numeric={{"7","8","9","Bksp"},{"4","5","6","Left"},{"1","2","3","Right"},{"-","0",".","Enter","Esc"}};float height=(bottom-top)/4f,old=paint.getTextSize();paint.setTextSize(ch*(cols<100?1.3f:.8f));for(int r=0;r<4;r++){float width=(right-left)/numeric[r].length;for(int i=0;i<numeric[r].length;i++)drawKey(canvas,numeric[r][i],left+i*width,top+r*height,width,height);}paint.setTextSize(old);return;}
  String[][] board=symbols?new String[][]{{"1","2","3","4","5","6","7","8","9","0"},{"@","#","$","%","&","*","(",")","_"},{"Shift","?","!","=","+",":",";","'","\"","Bksp"}}:new String[][]{{"q","w","e","r","t","y","u","i","o","p"},{"a","s","d","f","g","h","j","k","l"},{"Shift","z","x","c","v","b","n","m","Bksp"}};
  float rowHeight=(bottom-top)/4f,oldSize=paint.getTextSize();paint.setTextSize(Math.min(ch*(cols<100?1.3f:.85f),rowHeight*.47f));
  for(int r=0;r<3;r++){float width=(right-left)/board[r].length;for(int i=0;i<board[r].length;i++)drawKey(canvas,board[r][i],left+i*width,top+r*rowHeight,width,rowHeight);}
  String[] actions={symbols&&profileField!=3?"ABC":"123","-","/",".",",","Space","Prev",profileField==6?"Save":"Next","Esc"};float[] units={1.2f,1,1,1,1,3,1.3f,1.5f,1.2f};float total=0;for(float unit:units)total+=unit;float xx=left;
  for(int i=0;i<actions.length;i++){float width=(right-left)*units[i]/total;drawKey(canvas,actions[i],xx,top+3*rowHeight,width,rowHeight);xx+=width;}paint.setTextSize(oldSize);
 }
 private void drawKey(Canvas canvas,String raw,float xx,float yy,float width,float height){String label=raw.length()==1&&shift&&!symbols?raw.toUpperCase(java.util.Locale.ROOT):raw;RectF box=new RectF(xx+3,yy+3,xx+width-3,yy+height-3);Key key=new Key(raw,box);keyboardKeys.add(key);boolean selected=pressedKey!=null&&pressedKey.label.equals(raw);paint.setColor(selected?0xff203d49:0xff12212b);canvas.drawRoundRect(box,6,6,paint);paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(1.5f);paint.setColor(selected?ORANGE:0xff384858);canvas.drawRoundRect(box,6,6,paint);paint.setStyle(Paint.Style.FILL);boolean allowed=profileField>=7?(raw.length()!=1||Character.isDigit(raw.charAt(0))||((profileField==7||profileField==9)&&raw.equals("."))||(profileField==8&&raw.equals("-"))):profileField!=3||raw.length()!=1||Character.isDigit(raw.charAt(0))||raw.equals(".")||raw.equals(",")||raw.equals(" ");paint.setColor(allowed?ACCENT:0xff748596);float textSize=paint.getTextSize(),measured=paint.measureText(label);if(measured>box.width()-12)paint.setTextSize(textSize*(box.width()-12)/measured);Paint.FontMetrics fm=paint.getFontMetrics();canvas.drawText(label,box.centerX()-paint.measureText(label)/2,box.centerY()-(fm.ascent+fm.descent)/2,paint);paint.setTextSize(textSize);}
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
 private synchronized int volumeValue(){String header="";for(int r=0;r<Math.min(3,rows);r++)if(new String(chars[r]).contains(" Volume "))header=new String(chars[r]);int start=header.indexOf(" Volume "),end=start<0?-1:header.indexOf('%',start);try{return start<0||end<0?-1:Integer.parseInt(header.substring(start+8,end));}catch(NumberFormatException e){return -1;}}
 private synchronized int receiverSettingAt(float px,float py){int row=(int)(py/ch),col=(int)((px-originX)/cw),split=panelSplit();if(px<originX||row<split-2||row>=split)return -1;String line=new String(chars[row]);String[] labels={"Frequency:","Gain:","Squelch:","Sample rate:"};for(int i=0;i<labels.length;i++){int start=line.indexOf(labels[i]);if(start<0)continue;int end=cols-1;for(String next:labels){int at=line.indexOf(next);if(at>start)end=Math.min(end,at-1);}if(col>=start-1&&col<end)return i;}return -1;}
 private synchronized int recordRow(){for(int r=0;r<Math.min(rows,2);r++)if(new String(chars[r]).contains(" Rec . "))return r;return 0;}
 private synchronized int recordColumn(){return rows>0?new String(chars[recordRow()]).indexOf(" Rec . "):-1;}
 private synchronized boolean recordingEnabled(){return nativeRecording;}
 private synchronized boolean onRecorder(float px,float py){return profileField==-2&&inputRecMenu()&&menuRecBox.contains(px,py);}
 private void clickRecorder(){send("\033[95~");}
 void cancelRecordingHold(){removeCallbacks(recordHold);recordEligible=false;tracking=false;dragMode=0;oskGesture=false;pressedKey=null;removeCallbacks(pulse);haptics.clear();pulsePosted=false;postInvalidate();}
 private void updateHardwareKeyboard(){boolean detected=false;for(int id:InputDevice.getDeviceIds()){InputDevice device=InputDevice.getDevice(id);if(id>=0&&device!=null&&!device.isVirtual()&&device.getKeyboardType()==InputDevice.KEYBOARD_TYPE_ALPHABETIC){detected=true;break;}}boolean changed=hardwareKeyboard!=detected;hardwareKeyboard=detected;if(changed)cancelRecordingHold();invalidate();}
 @Override protected void onAttachedToWindow(){super.onAttachedToWindow();inputs.registerInputDeviceListener(this,new Handler(Looper.getMainLooper()));updateHardwareKeyboard();}
 @Override public void onInputDeviceAdded(int id){updateHardwareKeyboard();}
 @Override public void onInputDeviceChanged(int id){updateHardwareKeyboard();}
 @Override public void onInputDeviceRemoved(int id){updateHardwareKeyboard();}
 @Override public void onWindowFocusChanged(boolean focus){super.onWindowFocusChanged(focus);if(!focus)cancelRecordingHold();else updateHardwareKeyboard();}
 @Override protected void onDetachedFromWindow(){cancelRecordingHold();inputs.unregisterInputDeviceListener(this);super.onDetachedFromWindow();}
 private synchronized boolean nativePanelMenu(){String header=new String(chars[0]);return header.contains("1 Profiles")||header.contains("1 Profile Setup")||header.contains("1 Settings");}
 private void liveDrag(float px,float py){if(!tracking||cursor||profileField>=0)return;float dx=px-downX,dy=py-downY,density=getResources().getDisplayMetrics().density;
  if(dragMode==0){if(downSetting>=0&&Math.abs(dy)>12*density&&Math.abs(dy)>Math.abs(dx)*1.4f)dragMode=2;else if(graphStart&&Math.abs(dx)>12*density&&Math.abs(dx)>Math.abs(dy)*1.4f&&startVolume>=0)dragMode=1;else if((downY>=lowerPanelStart()*ch || (downY>=ch && downY<panelSplit()*ch && nativePanelMenu()))&&Math.abs(dy)>12*density&&Math.abs(dy)>Math.abs(dx)*1.4f)dragMode=3;}
  if(dragMode==1){int target=Math.max(0,Math.min(100,startVolume+(int)(dx/(8*density))));if(target!=lastVolume){lastVolume=target;send("\033[92;"+target+"~");}}
  else if(dragMode==2||dragMode==3){int notch=Math.max(-32,Math.min(32,(int)(-dy/(32*density)))),delta=notch-lastNotch;if(delta==0)return;lastNotch=notch;
   if(dragMode==2){while(delta!=0){int n=Math.max(-8,Math.min(8,delta));send("\033[91;"+downSetting+";"+n+"~");delta-=n;}}
   else{int col=Math.max(1,Math.min(cols,(int)((downX-originX)/cw)+1)),row=Math.max(1,Math.min(rows,(int)(downY/ch)+1));for(int i=0;i<Math.abs(delta);i++)send("\033[<"+(delta>0?65:64)+";"+col+";"+row+"M");}
  }
 }
 @Override public boolean onTouchEvent(MotionEvent event){int action=event.getActionMasked();float px=event.getX(),py=event.getY();
  if(menuItems!=null&&action==MotionEvent.ACTION_DOWN){cancelRecordingHold();recordGesture=false;recordKeyGesture=false;}
  if(menuItems!=null&&(recordGesture||(action==MotionEvent.ACTION_DOWN&&onRecorder(px,py)))){
   if(action==MotionEvent.ACTION_DOWN){cancelRecordingHold();recordGesture=true;recordEligible=true;recordWasOn=recordingEnabled();recordStarted=false;recordDownAt=android.os.SystemClock.uptimeMillis();if(!recordWasOn)postDelayed(recordHold,recordHoldMillis);invalidate();return true;}
   if(action==MotionEvent.ACTION_MOVE&&!onRecorder(px,py))cancelRecordingHold();
   if(action==MotionEvent.ACTION_POINTER_DOWN||action==MotionEvent.ACTION_CANCEL){cancelRecordingHold();recordGesture=false;return true;}
   if(action==MotionEvent.ACTION_UP){boolean stop=recordEligible&&recordWasOn&&!recordStarted&&onRecorder(px,py)&&recordingEnabled();cancelRecordingHold();recordGesture=false;if(stop)clickRecorder();performClick();}return true;
  }
  if(menuItems!=null){if(action==MotionEvent.ACTION_DOWN){menuDownY=py;menuDownScroll=menuScroll;}else if(action==MotionEvent.ACTION_MOVE){int change=(int)((menuDownY-py)/ch);menuScroll=Math.max(0,Math.min(menuItems.length-1,menuDownScroll+change));menuSelected=menuScroll;invalidate();}else if(action==MotionEvent.ACTION_UP){if(Math.abs(py-menuDownY)>ch*.35f)return true;for(int i=0;i<menuBoxes.size();i++)if(menuBoxes.get(i).contains(px,py)){chooseMenu(menuScroll+i);return true;}if(py<ch||py>=(panelSplit()-1)*ch)dismissPanelMenu();}return true;}
  if(action==MotionEvent.ACTION_DOWN){cancelRecordingHold();recordGesture=false;requestFocus();downX=px;downY=py;tracking=true;downSetting=receiverSettingAt(px,py);startVolume=volumeValue();lastVolume=startVolume;lastNotch=0;SpectrumFrame graph=spectrumFrame;graphStart=graph!=null&&graph.cols==cols&&graph.rows==rows&&py>=graph.top*ch&&py<graph.bottom*ch&&px>=originX+2*cw&&px<originX+(cols-2)*cw;
   if(showKeyboard()&&py>=keyboardTop()&&py<keyboardBottom()){pressedKey=keyAt(px,py);oskGesture=true;invalidate();return true;}
   if(onRecorder(px,py)){recordGesture=true;recordEligible=true;recordWasOn=recordingEnabled();recordStarted=false;recordDownAt=android.os.SystemClock.uptimeMillis();if(!recordWasOn)postDelayed(recordHold,recordHoldMillis);invalidate();}return true;}
  if(oskGesture){if(action==MotionEvent.ACTION_MOVE){pressedKey=keyAt(px,py);invalidate();}if(action==MotionEvent.ACTION_UP){Key key=keyAt(px,py);oskGesture=false;pressedKey=null;tracking=false;if(key!=null&&showKeyboard())activateKey(key);invalidate();performClick();}if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_POINTER_DOWN)cancelRecordingHold();return true;}
  if(recordGesture){if(action==MotionEvent.ACTION_MOVE&&!onRecorder(px,py))cancelRecordingHold();if(action==MotionEvent.ACTION_POINTER_DOWN||action==MotionEvent.ACTION_CANCEL)cancelRecordingHold();if(action==MotionEvent.ACTION_UP){boolean stop=recordEligible&&recordWasOn&&!recordStarted&&onRecorder(px,py)&&recordingEnabled();cancelRecordingHold();recordGesture=false;if(stop)clickRecorder();performClick();}if(action==MotionEvent.ACTION_CANCEL)recordGesture=false;return true;}
  if(action==MotionEvent.ACTION_CANCEL||action==MotionEvent.ACTION_POINTER_DOWN){cancelRecordingHold();return true;}
  if(action==MotionEvent.ACTION_MOVE){liveDrag(px,py);return true;}
  if(action==MotionEvent.ACTION_UP){if(!tracking)return true;liveDrag(px,py);tracking=false;if(dragMode!=0){dragMode=0;return true;}float dx=px-downX,dy=py-downY,density=getResources().getDisplayMetrics().density,split=lowerPanelStart()*ch;
   if(downY>=split&&py>=split&&Math.abs(dx)>48*density&&Math.abs(dx)>Math.abs(dy)*1.4f){send(dx<0?"\033[99C":"\033[99D");return true;}
   if(Math.abs(dx)>12*density||Math.abs(dy)>12*density)return true;
   int col=(int)((px-originX)/cw)+1,displayRow=(int)(py/ch),row=displayRow+1;if(profileKeyboard()&&!profileInPanel1&&displayRow>=1&&displayRow<lowerPanelStart()+1)row+=lowerPanelStart()-1;String header=new String(chars[0]),input=inputLabel(header);int inputAt=input.isEmpty()?-1:header.indexOf(input);
   if(!cursor&&profileField==-2&&row==1&&inputAt>=0&&col>inputAt&&col<=inputAt+input.length()&&inputAction!=null){inputAction.run();return true;}
   if(px>=originX&&col>0&&col<=cols&&row>0&&row<=rows){send("\033[<0;"+col+";"+row+"M");send("\033[<0;"+col+";"+row+"m");}performClick();return true;
  }return true;
 }
 synchronized String debugState(){JSONObject state=new JSONObject();try{int[] screen=new int[2];getLocationOnScreen(screen);state.put("screenX",screen[0]).put("screenY",screen[1]).put("windowFocus",hasWindowFocus()).put("headerText",new String(chars[0])).put("inputForeground",foreground[0][Math.min(9,cols-1)]).put("inputBackground",background[0][Math.min(9,cols-1)]).put("tracking",tracking).put("cols",cols).put("rows",rows).put("cw",cw).put("ch",ch).put("originX",originX).put("inputMenu",menuItems!=null).put("menuTitle",menuTitle).put("recording",nativeRecording).put("recLeft",menuRecBox.left).put("recTop",menuRecBox.top).put("recRight",menuRecBox.right).put("recBottom",menuRecBox.bottom).put("menuScroll",menuScroll).put("menuSelected",menuSelected).put("menuItems",menuItems==null?new JSONArray():new JSONArray(Arrays.asList(menuItems))).put("drawFrames",drawFrames).put("elapsedRealtimeNanos",android.os.SystemClock.elapsedRealtimeNanos()).put("spectrumPanelRows",panelSplit()).put("lowerPanelRow",lowerPanelStart()).put("spectrumFrames",spectrumFrames).put("spectrumPoints",spectrumFrame==null?0:spectrumFrame.levels.length).put("spectrumTop",spectrumFrame==null?0:spectrumFrame.top*ch).put("spectrumBottom",spectrumFrame==null?0:spectrumFrame.bottom*ch).put("profileField",profileField).put("profileInPanel1",profileInPanel1).put("aliasFontTop",aliasFontTop).put("aliasFontBottom",aliasFontBottom).put("hardwareKeyboard",hardwareKeyboard).put("oskVisible",showKeyboard()).put("profileKeyboardBottom",profileKeyboard()).put("keyboardTop",keyboardTop()).put("keyboardBottom",keyboardBottom()).put("dragMode",dragMode).put("tickRequests",tickRequests).put("startRequests",startRequests).put("stopRequests",stopRequests).put("keyRequests",keyRequests).put("hapticAccepted",hapticAccepted);JSONArray list=new JSONArray();for(Key key:keyboardKeys){JSONObject k=new JSONObject();k.put("label",key.label).put("left",key.box.left).put("top",key.box.top).put("right",key.box.right).put("bottom",key.box.bottom);list.put(k);}state.put("keys",list);}catch(Exception ignored){}return state.toString();}
 @Override public boolean onKeyUp(int code,KeyEvent event){if(recordKeyGesture&&(code==KeyEvent.KEYCODE_ENTER||code==KeyEvent.KEYCODE_SPACE)){boolean stop=recordEligible&&recordWasOn&&!recordStarted&&recordingEnabled()&&inputRecMenu()&&menuSelected==0;cancelRecordingHold();recordGesture=recordKeyGesture=false;if(stop)clickRecorder();return true;}return super.onKeyUp(code,event);}
 @Override public boolean performClick(){super.performClick();return true;}
 @Override public boolean onCheckIsTextEditor(){return false;}
 @Override public boolean onKeyDown(int code,KeyEvent event){if(menuItems!=null){if(inputRecMenu()&&menuSelected==0&&(code==KeyEvent.KEYCODE_ENTER||code==KeyEvent.KEYCODE_SPACE)){if(event.getRepeatCount()==0){cancelRecordingHold();recordGesture=recordKeyGesture=recordEligible=true;recordWasOn=recordingEnabled();recordStarted=false;recordDownAt=android.os.SystemClock.uptimeMillis();if(!recordWasOn)postDelayed(recordHold,recordHoldMillis);invalidate();}return true;}if(recordKeyGesture){cancelRecordingHold();recordGesture=recordKeyGesture=false;}if(code==KeyEvent.KEYCODE_ESCAPE||code==KeyEvent.KEYCODE_BACK){dismissPanelMenu();return true;}if(code==KeyEvent.KEYCODE_DPAD_UP||code==KeyEvent.KEYCODE_DPAD_DOWN){menuSelected=Math.max(0,Math.min(menuItems.length-1,menuSelected+(code==KeyEvent.KEYCODE_DPAD_UP?-1:1)));invalidate();return true;}if(code==KeyEvent.KEYCODE_MOVE_HOME||code==KeyEvent.KEYCODE_MOVE_END){menuSelected=code==KeyEvent.KEYCODE_MOVE_HOME?0:menuItems.length-1;invalidate();return true;}if(code==KeyEvent.KEYCODE_ENTER||code==KeyEvent.KEYCODE_SPACE){chooseMenu(menuSelected);return true;}return true;}String value=null;switch(code){case KeyEvent.KEYCODE_DPAD_LEFT:value="\033[D";break;case KeyEvent.KEYCODE_DPAD_RIGHT:value="\033[C";break;case KeyEvent.KEYCODE_DPAD_UP:value="\033[A";break;case KeyEvent.KEYCODE_DPAD_DOWN:value="\033[B";break;case KeyEvent.KEYCODE_ENTER:value="\r";break;case KeyEvent.KEYCODE_ESCAPE:value="\033";break;case KeyEvent.KEYCODE_DEL:value="\177";break;case KeyEvent.KEYCODE_FORWARD_DEL:value="\033[3~";break;case KeyEvent.KEYCODE_TAB:value=event.isShiftPressed()?"\033[Z":"\t";break;case KeyEvent.KEYCODE_MOVE_HOME:value="\033[H";break;case KeyEvent.KEYCODE_MOVE_END:value="\033[F";break;case KeyEvent.KEYCODE_F9:value="\033[20~";break;case KeyEvent.KEYCODE_F10:value="\033[21~";break;default:int character=event.getUnicodeChar();if(character>=32)value=new String(Character.toChars(character));}
  if(value!=null){send(value);return true;}return super.onKeyDown(code,event);
 }
}
