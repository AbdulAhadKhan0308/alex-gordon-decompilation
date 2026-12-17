package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.SystemClock;
import android.view.Gravity;
import android.widget.Button;
import android.widget.FrameLayout;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Plays the selected installation's silent slides or portrait dialogue. No gameplay clock runs here. */
final class StoryScreen extends FrameLayout {
    private static final class Section {
        final String id;
        final Map<String,String> fields=new HashMap<>();
        Section(String id) { this.id=id; }
        String value(String key) throws IOException {
            String s=fields.get(key);
            if (s==null || s.isEmpty()) throw new IOException("Missing "+id+"."+key);
            return s;
        }
        float number(String key,float fallback) throws IOException {
            if (!fields.containsKey(key)) return fallback;
            try {
                float n=Float.parseFloat(value(key));
                if (Float.isFinite(n) && Math.abs(n)<=180000) return n;
            } catch (NumberFormatException e) { throw new IOException("Invalid "+id+"."+key,e); }
            throw new IOException("Out of range "+id+"."+key);
        }
    }

    private static List<Section> sections(GameFolder folder,String file) throws IOException {
        String text=new String(folder.read("story/"+file+".ini",false),StandardCharsets.ISO_8859_1);
        List<Section> result=new ArrayList<>();
        Section section=null;
        for (String raw:text.split("\n")) {
            String s=raw.trim();
            if (s.isEmpty() || s.startsWith(";") || s.startsWith("#")) continue;
            if (s.startsWith("[") && s.endsWith("]")) {
                section=new Section(s.substring(1,s.length()-1));
                result.add(section);
                continue;
            }
            int at=s.indexOf('=');
            if (section==null || at<1 || section.fields.put(s.substring(0,at).trim(),s.substring(at+1).trim())!=null)
                throw new IOException("Invalid story field in "+file);
        }
        if (result.isEmpty()) throw new IOException("Empty story file: "+file);
        return result;
    }

    private static final class Pose {
        final float x,y,scale,alpha,angle,frame,noiseX,noiseY;
        Pose(Section section,String k,Pose from) throws IOException {
            x=section.number(k+"x",from==null ? 0 : from.x);
            y=section.number(k+"y",from==null ? 0 : from.y);
            scale=section.number(k+"scale",from==null ? 1 : from.scale);
            alpha=section.number(k+"alpha",from==null ? 255 : from.alpha);
            angle=section.number(k+"angle",from==null ? 0 : from.angle);
            frame=section.number(k+"frame",from==null ? 0 : from.frame);
            noiseX=section.number(k+"noise_x",from==null ? 0 : from.noiseX);
            noiseY=section.number(k+"noise_y",from==null ? 0 : from.noiseY);
            if (scale<0 || scale>32 || alpha<0 || alpha>255 || frame<0)
                throw new IOException("Invalid story pose: "+section.id);
        }
    }

    private static final class Track {
        final int start,end,frames;
        final boolean camera,flip,black;
        final String curve;
        final Pose a,b;
        final Bitmap sprite;
        final List<String> caption;

        Track(GameFolder folder,Section s,Map<String,Bitmap> images,BitmapFont font) throws IOException {
            start=(int)s.number("start_time",-1);
            end=(int)s.number("finish_time",-1);
            frames=(int)s.number("max_frame",1);
            if (start<0 || end<=start || frames<=0) throw new IOException("Invalid story timing: "+s.id);
            camera=s.id.startsWith("camera");
            black=s.id.equals("black");
            flip=s.number("flip_x",0)!=0;
            curve=s.fields.getOrDefault("(0)type","line");
            a=new Pose(s,"(0)",null);
            b=new Pose(s,"(1)",a);
            if (s.fields.containsKey("text")) {
                caption=font.wrap(folder.book().text(s.value("text")),(int)s.number("text_sx",600));
            } else caption=null;
            if (camera || black || caption!=null) sprite=null;
            else {
                String key=ScreenArt.stem(s.value("image"));
                if (!images.containsKey(key)) images.put(key,folder.picture(key));
                sprite=images.get(key);
                if (sprite.getHeight()%frames!=0) throw new IOException("Invalid story strip: "+key);
            }
        }

        float progress(int time) {
            float t=(time-start)/(float)(end-start);
            switch (curve) {
                case "sin": return (float)Math.sin(Math.PI*.5*t);
                case "cos": return 1-(float)Math.cos(Math.PI*.5*t);
                case "tan": case "move": return t*t*(3-2*t);
                case "impulse": return 0;
                default: return t;
            }
        }
    }

    private static final class Scene {
        final List<Track> tracks=new ArrayList<>();
        int duration,overlap;
        boolean illustrated;
    }

    private static final class Speech {
        final Bitmap face;
        final List<String> lines;
        final boolean right;
        final float x,introY,showY,outroY;
        Speech(Bitmap face,Section portrait,List<String> lines) throws IOException {
            this.face=face;
            this.lines=lines;
            right=portrait.number("align",-1)>0;
            x=portrait.number("show_x",right ? 750 : 50);
            showY=portrait.number("show_y",right ? 70 : 550);
            introY=portrait.number("intro_y",showY);
            outroY=portrait.number("outro_y",showY);
        }
    }

    static final class Reel {
        final BitmapFont font;
        final List<Scene> scenes=new ArrayList<>();
        final List<Speech> speeches=new ArrayList<>();
        final List<Integer> ends=new ArrayList<>();
        final List<Integer> chapters=new ArrayList<>();
        final String skip,menu;
        int duration,change=500,borderTime=1000,borderSize=150;
        boolean amulet;
        Bitmap background;
        ScreenArt victory;
        Reel(GameFolder folder,String font) throws IOException {
            this.font=folder.font(font);
            skip=folder.book().text("skip");
            menu=folder.book().text("menu");
        }
        void append(int length) {
            duration+=length;
            ends.add(duration);
        }
    }

    static Reel opening(GameFolder folder) throws IOException {
        Reel reel=new Reel(folder,"story");
        Map<String,Bitmap> images=new HashMap<>();
        for (int i=0;i<21;i++) {
            Scene scene=readScene(folder,"scene_"+i,images,reel.font);
            reel.scenes.add(scene);
            reel.append(scene.duration-scene.overlap);
        }
        return reel;
    }

    static String amuletChapter(int area) {
        String[] gems={"red","yellow","green","blue","magenta"};
        if (area<1 || area>gems.length) return null;
        return "diamond_"+gems[area-1]+"_0";
    }

    static Reel amulet(GameFolder folder,String chapter) throws IOException {
        Reel reel=new Reel(folder,"buble");
        reel.amulet=true;
        Scene scene=readScene(folder,chapter,new HashMap<>(),reel.font);
        reel.scenes.add(scene);
        reel.append(scene.duration);
        return reel;
    }

    private static Scene readScene(GameFolder folder,String file,Map<String,Bitmap> images,BitmapFont font)
            throws IOException {
        Scene scene=new Scene();
        for (Section s:sections(folder,file)) {
            if (s.id.equals("main")) {
                scene.overlap=(int)s.number("next_scene_time",0);
                continue;
            }
            Track track=new Track(folder,s,images,font);
            scene.tracks.add(track);
            if (track.sprite!=null) scene.illustrated=true;
            scene.duration=Math.max(scene.duration,track.end);
        }
        if (scene.overlap<0 || scene.duration<=scene.overlap) throw new IOException("Invalid scene duration: "+file);
        return scene;
    }

    static Reel conversation(GameFolder folder,String stage,NativeLevel level) throws IOException {
        if (!folder.has("story/story"+stage+".ini")) return null;
        Reel reel=speeches(folder,"story"+stage);
        int width=Math.min(1300,level.mapWidth);
        int[] origin=level.cameraView(width,600);
        reel.background=Bitmap.createBitmap(level.render(origin[0],origin[1],width,600),width,600,Bitmap.Config.ARGB_8888);
        return reel;
    }

    static Reel ending(GameFolder folder) throws IOException {
        Reel reel=speeches(folder,"epilog0","epilog1","epilog2");
        Map<String,Bitmap> images=new HashMap<>();
        for (int i=0;i<3;i++) reel.scenes.add(readScene(folder,"final_"+i,images,reel.font));
        if (folder.has("images/win/cats.jpg")) reel.victory=ScreenArt.victory(folder);
        return reel;
    }

    private static Reel speeches(GameFolder folder,String... chapters) throws IOException {
        Reel reel=new Reel(folder,"menu");
        Map<String,Section> portraits=new HashMap<>();
        Map<String,Bitmap> images=new HashMap<>();
        for (Section s:sections(folder,"char")) {
            if (s.id.startsWith("char")) portraits.put(s.value("name"),s);
            if (s.id.equals("change")) reel.change=(int)s.number("time",500);
            if (s.id.equals("border")) {
                reel.borderSize=(int)s.number("size",150);
                reel.borderTime=(int)s.number("time",1000);
            }
        }
        if (reel.borderTime<=0 || reel.borderSize<0 || reel.borderSize>=300)
            throw new IOException("Invalid dialogue border");
        if (reel.change<=0) throw new IOException("Invalid portrait fade time");
        for (String chapter:chapters) {
            reel.chapters.add(reel.duration);
            for (Section s:sections(folder,chapter)) {
                String character=s.value("char");
                Section face=portraits.get(character);
                if (face==null) throw new IOException("Missing speaker: "+character);
                if (!images.containsKey(character)) images.put(character,folder.picture(ScreenArt.stem(face.value("image"))));
                String message=folder.book().text(s.value("text"));
                List<String> lines=reel.font.wrap(message,(int)face.number("text_sx",600));
                int hold=(int)s.number("time",0);
                if (hold<=0) throw new IOException("Invalid conversation time");
                reel.speeches.add(new Speech(images.get(character),face,lines));
                // Longer exchanges in the recording stay up well beyond the nominal 2500 ms hold.
                reel.append(Math.max(hold+reel.change,1500+message.length()*65));
            }
        }
        return reel;
    }

    private final Reel reel;
    private final Paint paint=new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Rect source=new Rect();
    private final RectF dest=new RectF();
    private final Runnable next;
    private long clock;
    private int elapsed,index;
    private boolean finished;

    StoryScreen(Context context,Reel reel,Runnable home,Runnable next) {
        super(context);
        this.reel=reel; this.next=next;
        setBackgroundColor(Color.BLACK);
        setWillNotDraw(false);
        setContentDescription(reel.amulet ? "Amulet" : reel.speeches.isEmpty() ? "Prologue" :
                reel.background==null ? "Epilogue" : "Conversation");
        setOnClickListener(v -> advance());
        if (reel.speeches.isEmpty()) button(reel.menu,Gravity.START,home);
        button(reel.skip,Gravity.END,this::finish);
    }

    private void button(String label,int gravity,Runnable action) {
        Button b=new Button(getContext());
        b.setBackgroundColor(Color.TRANSPARENT);
        b.setText(label);
        b.setTextColor(0xffffce69);
        b.setShadowLayer(3,0,2,0xff5a320b);
        b.setOnClickListener(v -> action.run());
        addView(b,new LayoutParams(-2,-2,gravity|Gravity.BOTTOM));
    }

    void advance() {
        if (index+1>=reel.ends.size()) { finish(); return; }
        elapsed=reel.ends.get(index++);
        clock=SystemClock.uptimeMillis();
        invalidate();
    }

    void finish() {
        if (finished) return;
        finished=true;
        next.run();
    }

    void running(boolean play) {
        clock=play ? SystemClock.uptimeMillis() : 0;
        if (play) invalidate();
    }

    @Override protected void onDraw(Canvas c) {
        if (clock!=0 && !finished) {
            long now=SystemClock.uptimeMillis();
            elapsed+=(int)(now-clock);
            clock=now;
            while (index<reel.ends.size() && elapsed>=reel.ends.get(index)) index++;
            if (index==reel.ends.size()) {
                finished=true;
                post(next);
                return;
            }
            postInvalidateOnAnimation();
        }
        if (finished) return;
        int time=elapsed-(index==0 ? 0 : reel.ends.get(index-1));
        int save=c.save();
        float scale=Math.min(getWidth()/800f,getHeight()/600f);
        c.translate(getWidth()/2f,getHeight()/2f);
        c.scale(scale,scale);
        c.translate(-400,-300);
        if (reel.speeches.isEmpty()) {
            Scene scene=reel.scenes.get(index);
            if (index>0) {
                Scene previous=reel.scenes.get(index-1);
                if (time<previous.overlap) {
                    drawScene(c,previous,previous.duration-previous.overlap+time,scale);
                }
            }
            drawScene(c,scene,time,scale);
        }
        else dialogue(c,reel.speeches.get(index),time);
        c.restoreToCount(save);
    }

    private static float mix(float a,float b,float t) { return a+(b-a)*t; }

    private void drawScene(Canvas c,Scene scene,int time,float scale) {
        int save=c.save();
        if (scene.illustrated && !reel.amulet) {
            float zoom=Math.min(1.6f,getWidth()/(800*scale));
            c.scale(zoom,zoom,400,300);
        }
        slides(c,scene,time);
        c.restoreToCount(save);
    }

    private void slides(Canvas c,Scene scene,int time) {
        float opacity=1;
        if (scene.illustrated && !reel.amulet) c.clipRect(0,150,800,450);
        for (Track track:scene.tracks) {
            if (time<track.start || time>=track.end) continue;
            float t=track.progress(time);
            Pose a=track.a,b=track.b;
            float x=mix(a.x,b.x,t), y=mix(a.y,b.y,t), scale=mix(a.scale,b.scale,t);
            float alpha=mix(a.alpha,b.alpha,t);
            if (track.camera) {
                c.translate(400,300);
                c.scale(scale,scale);
                c.translate(-400-x+mix(a.noiseX,b.noiseX,t)*(float)Math.sin(time*.14),
                        -300-y+mix(a.noiseY,b.noiseY,t)*(float)Math.cos(time*.16));
                opacity=alpha/255f;
            } else if (track.caption!=null) {
                paint.setAlpha(Math.round(alpha*opacity));
                int lineY=reel.amulet ? Math.round(y)+reel.font.ascent :
                        Math.round(y)+50+reel.font.ascent/2-(track.caption.size()-1)*18;
                for (String line:track.caption) {
                    reel.font.draw(c,paint,line,400-reel.font.width(line)/2,lineY);
                    lineY+=36;
                }
            } else if (track.black) {
                c.drawARGB(Math.round(alpha),0,0,0);
            } else {
                int layer=c.save();
                int width=track.sprite.getWidth(),height=track.sprite.getHeight()/track.frames;
                int frame=(int)mix(a.frame,b.frame,t)%track.frames;
                c.translate(x+width*.5f,y+height*.5f);
                c.scale(track.flip ? -scale : scale,scale);
                c.rotate(-mix(a.angle,b.angle,t));
                source.set(0,frame*height,width,(frame+1)*height);
                dest.set(-width*.5f,-height*.5f,width*.5f,height*.5f);
                paint.setAlpha(Math.round(alpha*opacity));
                c.drawBitmap(track.sprite,source,dest,paint);
                c.restoreToCount(layer);
            }
        }
        paint.setAlpha(255);
    }

    private void dialogue(Canvas c,Speech speech,int time) {
        float space=0;
        if (reel.background!=null) {
            int width=reel.background.getWidth();
            int half=Math.round(Math.min(width*.5f,Math.max(400,300f*getWidth()/getHeight())));
            float move=Math.min(1f,Math.min(elapsed,reel.duration-elapsed)/(float)reel.borderTime);
            space=Math.min(reel.borderSize,Math.max(0,400f*getHeight()/getWidth()-300));
            int inset=Math.round((reel.borderSize-space)*move);
            source.set(width/2-half,inset,width/2+half,600-inset);
            dest.set(400-half,inset,400+half,600-inset);
            c.drawBitmap(reel.background,source,dest,paint);
        } else {
            for (int i=0;i<reel.scenes.size();i++) {
                int age=elapsed-reel.chapters.get(i);
                if (age<0) break;
                int saved=c.save();
                slides(c,reel.scenes.get(i),age);
                c.restoreToCount(saved);
            }
        }
        int remain=reel.ends.get(index)-elapsed;
        float fade=Math.min(1f,Math.min(time,remain)/(float)reel.change);
        paint.setAlpha(Math.round(fade*255));
        float y=mix(time<remain ? speech.introY : speech.outroY,speech.showY,fade)+(speech.right ? -space : space);
        float dx=speech.right ? getPaddingRight() : -getPaddingLeft();
        float margin=Math.max(0,300f*getWidth()/getHeight()-400);
        float shift=(speech.right ? margin : -margin)-dx/Math.min(getWidth()/800f,getHeight()/600f);
        c.drawBitmap(speech.face,speech.x+shift-speech.face.getWidth()*.5f,y-speech.face.getHeight()*.5f,paint);
        int lineY=Math.round(y)-12-(speech.lines.size()-1)*11;
        for (String line:speech.lines) {
            reel.font.draw(c,paint,line,Math.round(shift)+(speech.right ? 700-reel.font.width(line) : 100),lineY);
            lineY+=22;
        }
        paint.setAlpha(255);
    }
}
