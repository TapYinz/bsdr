package org.tapyinz.bsdr;

import android.graphics.Typeface;
import android.media.MediaPlayer;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import org.json.*;

final class SessionPlayer {
    private final MainActivity owner;
    private final MediaPlayer audio=new MediaPlayer();
    private final SeekBar seek;
    private final TextView status,play;
    private final ReplayCalls calls;
    private final History history=new History();
    private final ArrayList<LogEntry> events=new ArrayList<>();
    private int visibleEvents;
    private static class LogEntry {
        final int ms;
        final String text;
        LogEntry(int ms,String text){this.ms=ms;this.text=text;}
    }
    private class History extends BaseAdapter {
        public int getCount(){return visibleEvents;}
        public LogEntry getItem(int position){return events.get(visibleEvents-1-position);}
        public long getItemId(int position){return visibleEvents-1-position;}
        public View getView(int position,View reuse,ViewGroup parent){
            TextView v=reuse==null?label("",0xff9bafbf):(TextView)reuse;
            v.setTextSize(12);v.setText(getItem(position).text);
            return v;
        }
    }
    private final File data;
    private static class Frame {
        final long offset;
        final int size,count;
        Frame(long pos,int bytes,int count){offset=pos;size=bytes;this.count=count;}
    }
    private final TreeMap<Integer,Frame> index=new TreeMap<>();
    private RandomAccessFile timeline;
    private long shown=-1;
    private boolean ready,dragging;
    private volatile boolean closed;

    static File wav(File data){
        return new File(data.getParentFile(),data.getName().replaceFirst("\\.bsdr$", ".wav"));
    }
    static void choose(MainActivity owner){choose(owner,null);}
    private static void choose(MainActivity owner,File previous){
        File folder=new File(owner.getFilesDir(),"state/bsdr/recordings");
        File[] files=folder.listFiles(f->f.getName().endsWith(".bsdr") && wav(f).length()>44);
        final File[] sessions=files==null?new File[0]:files;
        Arrays.sort(sessions,(a,b)->Long.compare(b.lastModified(),a.lastModified()));
        String[] labels=new String[sessions.length];
        for(int i=0;i<sessions.length;i++){
            String name=sessions[i].getName().replaceFirst("^BSDR-","").replaceFirst("\\.bsdr$","");
            name=name.replaceFirst("^(........)-(..)(..)(..)","$1  $2:$3:$4")
                     .replaceFirst("^([0-9]{4})([0-9]{2})([0-9]{2})","$1-$2-$3");
            labels[i]=name+"\t"+time((int)((wav(sessions[i]).length()-44)/96));
        }
        owner.terminal.list("Recordings",labels,Math.max(0,Arrays.asList(sessions).indexOf(previous)),i->{
            if(owner.terminal.canPlay())new SessionPlayer(owner,sessions[i]);
            else owner.message("Stop recording and reception before playback.");
        });
    }
    static String time(int ms){
        return String.format(Locale.US,"%02d:%02d",ms/60000,ms/1000%60);
    }
    private TextView label(String text,int color){
        TextView v=new TextView(owner);
        v.setTypeface(Typeface.MONOSPACE);v.setTextSize(14);v.setTextColor(color);v.setText(text);
        v.setPadding(12,6,12,6);
        return v;
    }
    private LinearLayout panel(String title,View content){
        LinearLayout box=new LinearLayout(owner);
        box.setOrientation(LinearLayout.VERTICAL);
        box.addView(label(title,0xff6cd4cb));
        box.addView(content,new LinearLayout.LayoutParams(-1,0,1));
        return box;
    }
    private SessionPlayer(MainActivity activity,File file){
        owner=activity;data=file;
        LinearLayout layout=new LinearLayout(owner);
        layout.setOrientation(LinearLayout.VERTICAL);layout.setBackgroundColor(0xff0d1116);
        layout.setPadding(14,14,14,14);
        LinearLayout bar=new LinearLayout(owner);
        play=label("[Play]",0xffffad50);
        TextView end=label("[Back]",0xff59e0da),save=label("[Export]",0xff59e0da);
        status=label("Loading…",0xff9bafbf);
        int height=Math.round(46*owner.getResources().getDisplayMetrics().density);
        for(TextView v:new TextView[]{play,save,end,status}){
            v.setMinHeight(height);v.setGravity(Gravity.CENTER_VERTICAL);
        }
        bar.addView(play);bar.addView(status,new LinearLayout.LayoutParams(0,-2,1));bar.addView(save);bar.addView(end);
        layout.addView(bar);
        seek=new SeekBar(owner);seek.setEnabled(false);layout.addView(seek);
        calls=new ReplayCalls(owner);
        ScrollView table=new ScrollView(owner);
        table.addView(calls);
        ListView log=new ListView(owner);
        log.setDivider(null);log.setAdapter(history);
        log.setOnItemClickListener((parent,v,pos,id)->{
            if(!ready)return;
            int target=history.getItem(pos).ms;
            audio.seekTo(target,MediaPlayer.SEEK_CLOSEST);
            show(target);
        });
        LinearLayout panels=new LinearLayout(owner);
        LinearLayout now=panel("Now Playing",table),past=panel("Events",log);
        panels.addView(now);panels.addView(past);
        layout.addView(panels,new LinearLayout.LayoutParams(-1,0,1));
        layout.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{
            if(r-l==or-ol && b-t==ob-ot)return;
            boolean wide=owner.terminal.getWidth()>owner.terminal.getHeight();
            panels.setOrientation(wide?LinearLayout.HORIZONTAL:LinearLayout.VERTICAL);
            for(View part:new View[]{now,past})part.setLayoutParams(wide?
                new LinearLayout.LayoutParams(0,-1,part==now?1.2f:1):new LinearLayout.LayoutParams(-1,0,1));
        });
        owner.player=this;
        owner.showReplay(layout);
        end.setOnClickListener(v->close());
        save.setOnClickListener(v->{pause();owner.exportRecording(data);});
        play.setOnClickListener(v->{
            if(!ready)return;
            if(audio.isPlaying())pause();
            else{audio.start();play.setText("[Pause]");refresh();}
        });
        seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onStartTrackingTouch(SeekBar s){dragging=true;}
            public void onProgressChanged(SeekBar s,int ms,boolean user){if(user && ready)show(ms);}
            public void onStopTrackingTouch(SeekBar s){
                audio.seekTo(s.getProgress(),MediaPlayer.SEEK_CLOSEST);dragging=false;
            }
        });
        audio.setOnSeekCompleteListener(p->refresh());
        audio.setOnCompletionListener(p->{play.setText("[Play]");show(p.getDuration());});
        audio.setOnErrorListener((p,a,b)->{fail();return true;});
        audio.setOnPreparedListener(p->{
            ready=true;seek.setMax(p.getDuration());seek.setEnabled(true);
            show(0);
        });
        new Thread(this::load,"bsdr-index").start();
    }
    void pause(){
        if(ready && !closed && audio.isPlaying()){audio.pause();play.setText("[Play]");}
    }
    void toggle(){if(ready && !closed)play.performClick();}
    void close(){
        if(closed)return;
        release();
        choose(owner,data);
    }
    void release(){
        if(closed)return;
        closed=true;seek.removeCallbacks(update);audio.release();
        if(timeline!=null)try{timeline.close();}catch(IOException ignored){}
        owner.hideReplay();
    }
    private void fail(){
        if(closed)return;
        close();owner.message("Cannot read this recording");
    }
    // Keep event history and offsets. Read just the call snapshot at the playhead.
    private void load(){
        try(BufferedInputStream stream=new BufferedInputStream(new FileInputStream(data))){
            long start=0,pos=0;
            ByteArrayOutputStream line=new ByteArrayOutputStream();
            byte[] block=new byte[65536];
            for(int n;!closed && (n=stream.read(block))!=-1;){
                int first=0;
                for(int i=0;i<n;i++){
                    if(block[i]!=10)continue;
                    line.write(block,first,i-first);
                    JSONObject record=new JSONObject(line.toString("UTF-8"));
                    if(start==0){
                        if(record.getInt("bsdr")!=1)throw new IOException();
                    }else{
                        int ms=record.getInt("ms");
                        JSONArray log=record.getJSONArray("events");
                        for(int j=log.length()-1;j>=0;j--){
                            JSONArray event=log.getJSONArray(j);
                            events.add(new LogEntry(ms,event.getString(0)+"  "+event.getString(1)));
                        }
                        index.put(ms,new Frame(start,line.size(),events.size()));
                    }
                    line.reset();first=i+1;start=pos+first;
                }
                line.write(block,first,n-first);pos+=n;
            }
            if(!index.containsKey(0))throw new IOException();
            owner.runOnUiThread(()->{
                if(closed)return;
                try{
                    timeline=new RandomAccessFile(data,"r");
                    audio.setDataSource(wav(data).getPath());audio.prepareAsync();
                }catch(Exception e){fail();}
            });
        }catch(Exception e){owner.runOnUiThread(this::fail);}
    }
    private final Runnable update=this::refresh;
    private void refresh(){
        if(closed || !ready)return;
        seek.removeCallbacks(update);
        if(!dragging)show(audio.getCurrentPosition());
        if(!closed && audio.isPlaying())seek.postDelayed(update,65);
    }
    private void show(int ms){
        if(closed)return;
        if(!dragging)seek.setProgress(ms);
        status.setText(time(ms)+" / "+time(seek.getMax()));
        Frame entry=index.floorEntry(Math.max(0,ms)).getValue();
        long offset=entry.offset;
        if(offset==shown)return;
        try{
            timeline.seek(offset);
            byte[] bytes=new byte[entry.size];
            timeline.readFully(bytes);
            String line=new String(bytes,StandardCharsets.UTF_8);
            JSONObject frame=new JSONObject(line);
            calls.snapshot(frame);
            visibleEvents=entry.count;
            history.notifyDataSetChanged();
            shown=offset;
        }catch(Exception e){fail();}
    }
}
