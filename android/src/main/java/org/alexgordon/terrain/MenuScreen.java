package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.function.Consumer;

/** Scene art is in logical pixels. Keep actions as real, focusable Android controls. */
abstract class MenuScreen extends ViewGroup {
    final ScreenArt art;
    final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    private final Rect source=new Rect();
    private final RectF dest=new RectF();
    private final long start=SystemClock.uptimeMillis();
    float w,h,unit,left,top,right,bottom;

    MenuScreen(Context context,ScreenArt art) {
        super(context);
        this.art=art;
        setWillNotDraw(false);
        setBackgroundColor(0xff135572);
    }

    final class Action extends Button {
        private final BitmapFont font;
        private final Bitmap sheet;
        private final int columns;
        private String label;
        private int textWidth;

        Action(String label,Bitmap sheet,int columns,BitmapFont font,Runnable click) {
            super(MenuScreen.this.getContext());
            this.sheet=sheet; this.columns=columns; this.font=font;
            label(label);
            setAllCaps(false);
            setBackground(null);
            setPadding(0,0,0,0);
            setStateListAnimator(null);
            setOnClickListener(v -> click.run());
            addView(this);
        }

        void label(String text) {
            label=text;
            textWidth=font.width(label);
            setText(label);
        }

        @Override protected void onDraw(Canvas c) {
            int width=getWidth(),height=getHeight();
            if (sheet!=null) {
                int frame=columns==1 ? 0 : isPressed() ? 1 : isFocused() ? 2 : 0;
                int sw=sheet.getWidth()/columns;
                source.set(sw*frame,0,sw*(frame+1),sheet.getHeight());
                dest.set(0,0,width,height);
                c.drawBitmap(sheet,source,dest,paint);
            }
            if (textWidth>0) {
                float scale=Math.min(width*.77f/textWidth,Math.min(height*.52f/font.ascent,
                        unit*(h>900 ? 1.95f : 1.18f)));
                int save=c.save();
                c.translate(width*.5f,height*(isPressed() ? .53f : .48f));
                c.scale(scale,scale);
                font.draw(c,paint,label,-textWidth/2,font.ascent/2);
                c.restoreToCount(save);
            }
            if (isFocused() || (isPressed() && sheet==null)) {
                paint.setColor(0x55ffd366);
                c.drawRoundRect(0,0,width,height,height/3f,height/3f,paint);
                paint.setColor(Color.WHITE);
            }
        }
    }

    Action action(String id,Runnable click) {
        ScreenArt.Piece piece=art.layout.get(id);
        Bitmap image=art.images.get(piece.image);
        return new Action(art.labels.getOrDefault(id,""),image,image==null ? 1 : 3,art.font,click);
    }

    void place(View v,float x,float y,float width,float height) {
        int l=Math.round(x*unit), t=Math.round(y*unit);
        int vw=Math.round(width*unit), vh=Math.round(height*unit);
        v.measure(MeasureSpec.makeMeasureSpec(vw,MeasureSpec.EXACTLY),MeasureSpec.makeMeasureSpec(vh,MeasureSpec.EXACTLY));
        v.layout(l,t,l+vw,t+vh);
    }

    @Override protected void onMeasure(int width,int height) {
        setMeasuredDimension(MeasureSpec.getSize(width),MeasureSpec.getSize(height));
    }

    @Override protected void onLayout(boolean changed,int l,int t,int r,int b) {
        if (r<=l || b<=t) return;
        unit=Math.min((r-l)/800f,(b-t)/600f);
        w=(r-l)/unit; h=(b-t)/unit;
        left=getPaddingLeft()/unit; right=w-getPaddingRight()/unit;
        top=getPaddingTop()/unit; bottom=h-getPaddingBottom()/unit;
        arrange();
    }

    @Override protected void onDraw(Canvas canvas) {
        if (unit<=0) return;
        int save=canvas.save();
        canvas.scale(unit,unit);
        long elapsed=SystemClock.uptimeMillis()-start;
        scene(canvas,elapsed);
        canvas.restoreToCount(save);
        if (animated(elapsed) && isShown() && hasWindowFocus()) postInvalidateDelayed(40);
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) invalidate();
    }

    abstract void arrange();
    abstract void scene(Canvas c,long elapsed);
    boolean animated(long elapsed) { return false; }

    void draw(Canvas c,String id,float x,float y,float width,float height) {
        dest.set(x,y,x+width,y+height);
        c.drawBitmap(art.images.get(id),null,dest,paint);
    }

    void piece(Canvas c,String id) {
        ScreenArt.Piece p=art.layout.get(id);
        draw(c,p.image,p.x,p.y,p.w,p.h);
    }

    void slice(Canvas c,String id,int from,int to,float x,float y,float width,float height) {
        Bitmap image=art.images.get(id);
        source.set(from,0,to,image.getHeight());
        dest.set(x,y,x+width,y+height);
        c.drawBitmap(image,source,dest,paint);
    }

    void rows(Canvas c,String id,int from,int to,float x,float y,float width,float height) {
        Bitmap image=art.images.get(id);
        source.set(0,from,image.getWidth(),to);
        dest.set(x,y,x+width,y+height);
        c.drawBitmap(image,source,dest,paint);
    }

    void centered(Canvas c,BitmapFont font,String label,float x,float y) {
        font.draw(c,paint,label,Math.round(x)-font.width(label)/2,Math.round(y)+font.ascent/2);
    }

    static final class Choices extends MenuScreen {
        private final String title;
        private final String[] labels;
        private final Action[] rows;
        private final Action close,prev,next;
        private int offset;

        Choices(Context context,ScreenArt art,String title,String[] labels,java.util.function.IntConsumer select,
                Runnable dismiss) {
            super(context,art);
            this.title=title;
            this.labels=labels;
            setContentDescription(title);
            setBackgroundColor(0x66000000);
            rows=new Action[Math.min(4,labels.length)];
            for (int i=0;i<rows.length;i++) {
                int row=i;
                rows[i]=new Action("",select==null ? null : art.images.get("big_button"),3,art.font,
                        () -> { if (select!=null) select.accept(offset+row); });
                if (select==null) { rows[i].setFocusable(false); rows[i].setClickable(false); }
            }
            Bitmap sheet=art.images.get("button_small");
            close=new Action("Close",sheet,3,art.font,dismiss);
            prev=new Action("Back",sheet,3,art.font,() -> page(offset-rows.length));
            next=new Action("Next",sheet,3,art.font,() -> page(offset+rows.length));
            page(0);
        }

        private void page(int start) {
            offset=start;
            for (int i=0;i<rows.length;i++) {
                if (i+start<labels.length) rows[i].label(labels[start+i]);
                rows[i].setVisibility(i+start<labels.length ? VISIBLE : INVISIBLE);
            }
            prev.setVisibility(start>0 ? VISIBLE : INVISIBLE);
            next.setVisibility(start+rows.length<labels.length ? VISIBLE : INVISIBLE);
        }

        @Override void arrange() {
            for (int i=0;i<rows.length;i++)
                place(rows[i],w/2-179,h/2-105+60*i,358,56);
            place(close,w/2-74,h/2+144,148,60);
            place(prev,w/2-210,h/2+144,130,60);
            place(next,w/2+80,h/2+144,130,60);
        }

        @Override void scene(Canvas c,long t) {
            draw(c,"dialog_big",w/2-284,h/2-267,568,533);
            centered(c,art.font,title,w/2,h/2-139);
        }
    }

    static final class Prompt extends MenuScreen {
        private final Action yes,no;
        private final BitmapFont font;
        private final List<String> lines;
        private float zoom;

        Prompt(Context context,ScreenArt art,String message,Runnable accept,Runnable decline) {
            super(context,art);
            setBackgroundColor(0x66000000);
            setContentDescription(message);
            Bitmap sheet=art.images.get("button_small");
            yes=new Action(art.labels.get(decline==null ? "ok" : "yes"),sheet,3,art.font,accept);
            no=decline==null ? null : new Action(art.labels.get("no"),sheet,3,art.font,decline);
            font=message.equals(art.labels.get("help")) ? art.small : art.font;
            lines=font.wrap(message,330);
        }

        @Override void arrange() {
            zoom=Math.min(1.6f,Math.min(w/456,h/560));
            place(yes,w/2-(no==null ? 81 : 165)*zoom,h/2+32*zoom,163*zoom,50*zoom);
            if (no!=null) place(no,w/2+3*zoom,h/2+32*zoom,163*zoom,50*zoom);
        }

        @Override void scene(Canvas c,long t) {
            c.translate(w/2,h/2);
            c.scale(zoom,zoom);
            draw(c,"dialog_small",-217,-126,434,252);
            int step=Math.min(30,106/lines.size());
            float y=-30-(lines.size()-1)*step*.5f;
            for (String line:lines) {
                centered(c,font,line,0,y);
                y+=step;
            }
        }
    }

    static final class Pause extends MenuScreen {
        private final Action[] items;

        Pause(Context context,ScreenArt art,String[] labels,Consumer<String> choose) {
            super(context,art);
            setBackgroundColor(0x66000000);
            setContentDescription("Paused");
            items=new Action[labels.length];
            for (int i=0;i<labels.length;i++) {
                String label=labels[i];
                items[i]=new Action(label,art.images.get("button_small"),3,art.font,() -> choose.accept(label));
            }
        }

        @Override void arrange() {
            for (int i=0;i<items.length;i++)
                place(items[i],w/2-218+222*(i%2),h/2-107+78*(i/2),214,72);
        }

        @Override void scene(Canvas c,long t) {
            draw(c,"dialog_big",w/2-284,h/2-267,568,533);
            centered(c,art.font,"PAUSED",w/2,h/2-139);
        }
    }

    static final class Options extends MenuScreen {
        private final Action[] settings;
        private final Action done,folder,viewer;

        Options(Context context,ScreenArt art,String[] labels,boolean[] enabled,
                java.util.function.BiConsumer<Integer,Boolean> toggle,Runnable close,Runnable pick,Runnable inspect) {
            super(context,art);
            setBackgroundColor(0x66000000);
            setContentDescription("Options");
            settings=new Action[labels.length];
            for (int i=0;i<labels.length;i++) {
                int index=i;
                settings[i]=new Action(labels[i],null,1,art.font,() -> {
                    boolean value=!settings[index].isActivated();
                    settings[index].setActivated(value);
                    toggle.accept(index,value);
                    invalidate();
                });
                settings[i].setActivated(enabled[i]);
            }
            Bitmap sheet=art.images.get("button_small");
            done=new Action("Done",sheet,3,art.font,close);
            viewer=inspect==null ? null : new Action("Viewer",sheet,3,art.font,inspect);
            folder=pick==null ? null : new Action("Choose data folder",sheet,3,art.font,pick);
        }

        @Override void arrange() {
            for (int i=0;i<settings.length;i++) place(settings[i],w/2-153,h/2-122+i*62,342,62);
            if (viewer!=null) place(viewer,w/2+53,h/2+74,158,58);
            if (folder!=null) place(folder,w/2-211,h/2+74,262,58);
            place(done,w/2-95,h/2+144,190,60);
        }

        @Override void scene(Canvas c,long t) {
            draw(c,"dialog_big",w/2-284,h/2-267,568,533);
            centered(c,art.font,"OPTIONS",w/2,h/2-139);
            for (int i=0;i<settings.length;i++) {
                int x=settings[i].isActivated() ? 0 : 36;
                slice(c,"checkbox",x,x+36,w/2-147,h/2-112+62*i,36,42);
            }
        }
    }

    static final class Startup extends MenuScreen {
        private int percent;

        Startup(Context context,ScreenArt art) {
            super(context,art);
            setContentDescription("Loading game");
        }

        void progress(int value) {
            percent=value;
            invalidate();
        }

        @Override void scene(Canvas c,long t) {
            if (w>800 || h>600) {
                draw(c,"ambient",0,0,w,h);
                c.drawColor(0x66000000);
            }
            c.translate(w/2-400,h/2-300);
            piece(c,"sprBack");
            ScreenArt.Piece bar=art.layout.get("loadingBar");
            int save=c.save();
            c.clipRect(bar.x,bar.y,bar.x+bar.w*percent/100f,bar.y+bar.h);
            piece(c,"loadingBar");
            c.restoreToCount(save);
            centered(c,art.font,art.labels.get("txtLoading"),bar.x+bar.w/2f,bar.y+bar.h/2f);
        }

        @Override void arrange() {}
    }

    static final class Home extends MenuScreen {
        private final List<Action> actions=new ArrayList<>();
        private final Action player;
        private final String greeting;
        private final String[] buttons={"btnStart","btnOptions","btnScore","btnShop","btnExit"};
        private final PorterDuffXfermode light=new PorterDuffXfermode(PorterDuff.Mode.ADD);

        Home(Context context,ScreenArt art,String name,Consumer<String> select) {
            super(context,art);
            greeting=art.labels.get("greeting")+" "+name;
            for (String id:buttons) actions.add(action(id,() -> select.accept(id)));
            player=new Action(art.labels.get("btnWelcome"),null,1,art.small,() -> select.accept("btnWelcome"));
            player.setContentDescription(greeting+". "+player.getText());
            setContentDescription("Main menu");
        }

        @Override boolean animated(long elapsed) { return true; }

        @Override void arrange() {
            boolean tall=h>=985;
            float zoom=tall ? Math.min(2.15f,(bottom-515)/380) : Math.min(1.25f,(bottom-top)/565);
            float y=tall ? (bottom+510-367*zoom)/2 : top+16;
            for (int i=0;i<actions.size();i++) {
                ScreenArt.Piece p=art.layout.get(buttons[i]);
                float height=(tall ? (i==0 ? 95 : 65) : p.h)*zoom;
                float width=Math.abs(p.w)*zoom;
                place(actions.get(i),tall ? (w-width)/2 : left+Math.max(0,p.x),
                        tall ? y : top+Math.max(p.y,15)*zoom,width,height);
                y+=height+(i==0 ? 12 : 0);
            }
            place(player,right-292,top+29,292,58);
        }

        @Override void scene(Canvas c,long t) {
            draw(c,"sky_back",0,0,w,489);
            draw(c,"underwater",0,450,w,h-450);
            for (Map.Entry<String,ScreenArt.Piece> entry:art.layout.entrySet()) {
                String id=entry.getKey();
                ScreenArt.Piece p=entry.getValue();
                if (id.startsWith("cloud")) {
                    float width=Math.abs(p.w);
                    float x=(p.x+width+t*.012f)%(w+width)-width;
                    draw(c,p.image,x,p.y,width,p.h);
                }
            }
            // Widen only the open water. Keep the chair, character and the two shorelines in register.
            slice(c,"semiback",0,424,0,0,424,520);
            slice(c,"semiback",424,440,424,0,w-784,520);
            slice(c,"semiback",440,800,w-360,0,360,520);
            slice(c,"water",0,424,0,299,424,195);
            slice(c,"water",424,565,424,299,w-659,195);
            slice(c,"water",565,800,w-235,299,235,195);
            float bob=(float)Math.sin(t*.0019)*5;
            draw(c,"wave2",0,451+bob,w,68);
            draw(c,"wave1",0,455-bob,w,68);
            paint.setXfermode(light);
            paint.setAlpha(110);
            draw(c,"caustics",-10+bob,472-bob,w+20,h-465);
            paint.setXfermode(null);
            paint.setAlpha(255);
            for (Map.Entry<String,ScreenArt.Piece> entry:art.layout.entrySet()) {
                String id=entry.getKey();
                if (id.startsWith("palm") || id.startsWith("leaf") || id.equals("menu_palm")) {
                    ScreenArt.Piece p=entry.getValue();
                    float x=p.x+(p.x>424 ? w-800 : 0);
                    int leaf=c.save();
                    if (!id.equals("menu_palm")) c.rotate((float)Math.sin(t*.00085+p.x)*2,x+p.w*.5f,p.y);
                    draw(c,p.image,x,p.y,p.w,p.h);
                    c.restoreToCount(leaf);
                }
            }
            piece(c,"hero_body");
            if (t%2900>2750) piece(c,"hero_eyes");
            paint.setAlpha(119);
            for (int i=0;i<20;i++) {
                float x=(i*67+t*.04f)%(w+190)-100;
                float y=523+(h-542)*(.48f+.28f*(float)Math.sin(.002*t+i*.6f));
                draw(c,"fish1_body",x,y,11,5);
            }
            paint.setAlpha(255);
            for (int i=0;i<5;i++) {
                float x=(i*213+t*.028f)%(w+50)-50;
                float y=528+(h-550)*(.45f+.35f*(float)Math.sin(t*.002+i));
                draw(c,"fish_big",x,y,44,26);
            }
            draw(c,"welcome_board",right-292,top,292,151);
            float fit=Math.min(1,251f/art.font.width(greeting));
            c.translate(right-146,top+27);
            c.scale(fit,fit);
            centered(c,art.font,greeting,0,0);
        }
    }

    static final class Loading extends MenuScreen {
        private final ScreenArt.Loading load;
        private final Action ready;
        private int percent;

        Loading(Context context,ScreenArt.Loading load,Runnable next) {
            super(context,load.art);
            this.load=load;
            ready=new Action("TAP TO PLAY",null,1,art.font,next);
            ready.setVisibility(INVISIBLE);
            setContentDescription("Loading level "+load.stage);
        }

        void progress(int value) {
            percent=value;
            if (value==100) {
                ready.setVisibility(VISIBLE);
                setContentDescription("Level "+load.stage+" ready");
                setOnClickListener(v -> ready.performClick());
                ready.requestFocus();
            }
            invalidate();
        }

        @Override boolean animated(long elapsed) { return true; }
        @Override void arrange() { place(ready,w*.49f-170,h*.875f-45,340,90); }
        @Override void scene(Canvas c,long t) {
            float sx=Math.max(w/800,Math.min(h/600,2)),x=w*.49f-392*sx;
            draw(c,"back",x,0,sx*800,h);
            int saved=c.save();
            float tipScale=h>900 ? 1.23f : 1;
            c.translate(w/2-400*tipScale,(h-600)*.28f);
            c.scale(tipScale,tipScale);
            draw(c,"tutwindow",100,100,605,156);
            if (art.images.containsKey("tip")) draw(c,"tip",116,116,124,124);
            int lineY=178-(load.lines.size()-1)*11;
            for (String line:load.lines) {
                load.font.draw(c,paint,line,art.images.containsKey("tip") ? 250 : 127,lineY);
                lineY+=22;
            }
            float bounce=(float)Math.abs(Math.sin(t*.005))*8;
            c.restoreToCount(saved);
            float zoom=Math.min(1.7f,h/600);
            draw(c,"hamster",w/2-103*zoom,h*.825f-205*zoom-bounce,204*zoom,205*zoom+bounce);
            saved=c.save();
            c.translate(x,0);
            c.scale(sx,h/600);
            c.clipRect(256,512,256+2.72f*percent,538);
            piece(c,"sprBar");
            c.restoreToCount(saved);
            if (percent<100) centered(c,art.font,art.labels.get("wait"),w*.49f,h*.875f);
        }
    }

    static final class Victory extends MenuScreen {
        private final Action done;

        Victory(Context context,ScreenArt art,Runnable next) {
            super(context,art);
            done=new Action("TAP TO CONTINUE",null,1,art.font,next);
            setOnClickListener(v -> done.performClick());
            setContentDescription("Campaign complete");
        }

        @Override boolean animated(long elapsed) { return true; }
        @Override void arrange() { place(done,w/2-195,bottom-78,390,78); }

        @Override void scene(Canvas c,long t) {
            float wave=(float)Math.sin(t*.002)*3;
            draw(c,"win_back_sky",0,0,w,h*.57f);
            draw(c,"win_back_water",0,h*.56f+wave,w,h*.44f+4);
            for (int i=0;i<5;i++) {
                float u=((t+520*i)%2600)/2600f;
                float x=w*(.32f+(i*7%11)*.06f),y=h*(.09f+(i*3%7)*.048f);
                paint.setColor(i%2==0 ? 0xffffdc6b : 0xffc6adff);
                paint.setAlpha(Math.round(255*(1-u)));
                for (int j=0;j<28;j++) {
                    double a=j*Math.PI/14;
                    float radius=(j%3==0 ? 75 : 132)*u;
                    c.drawCircle(x+radius*(float)Math.cos(a),y+radius*(float)Math.sin(a)+60*u*u,3,paint);
                }
            }
            paint.setColor(Color.WHITE);
            float y=h*.57f-341;
            draw(c,"island",0,y,w,516);
            draw(c,"cats",w*.25f-103,y+301,206,144);
        }
    }
}
