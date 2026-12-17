package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.RectF;
import android.view.MotionEvent;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/** Pan the local map to the selected stop, without changing the campaign's numeric order. */
final class TravelScreen extends MenuScreen {
    private final List<GameFolder.Stop> stops=new ArrayList<>();
    private final int[] dots,stars;
    private final Action home,play,island,prev,next;
    private final String balance,starCount;
    private final Rect flagFrame=new Rect();
    private final RectF flagArea=new RectF();
    private int selected;
    private float center;

    TravelScreen(Context context,ScreenArt art,GameFolder.Route route,List<String> installed,
                 PlaySave save,String target,Runnable menu,Runnable shop,Consumer<String> start) {
        super(context,art);
        dots=route.dots;
        for (GameFolder.Stop stop:route.stops.values()) if (installed.contains(stop.id)) {
            if (stop.id.equals(target)) selected=stops.size();
            stops.add(stop);
        }
        if (stops.isEmpty()) throw new IllegalArgumentException("No local stages on the map");
        stars=new int[stops.size()];
        int total=0;
        for (int i=0;i<stops.size();i++) {
            stars[i]=save.stars(stops.get(i).id);
            total+=Math.max(0,stars[i]);
        }
        starCount=Integer.toString(total);
        balance=String.format(Locale.ROOT,"%07d",save.balance());
        home=action("btnMenu",menu);
        island=action("btnTrophy",shop);
        play=new Action(art.labels.get("btnPlay"),null,1,art.font,() -> start.accept(stops.get(selected).id));
        prev=action("btnPrev",() -> select(selected-1));
        next=action("btnNext",() -> select(selected+1));
        prev.setContentDescription("Previous level");
        next.setContentDescription("Next level");
        select(selected);
        center=stops.get(selected).x;
    }

    private void select(int i) {
        selected=(i+stops.size())%stops.size();
        String id=stops.get(selected).id;
        setContentDescription("Map "+id+": "+art.labels.get(id));
        invalidate();
    }

    @Override void arrange() {
        place(home,left,bottom-66,145,66);
        place(island,right-145,bottom-66,145,66);
        place(play,w/2-80,bottom-80,160,80);
        place(prev,left,h/2-40,66,80);
        place(next,right-66,h/2-40,66,80);
    }

    private float cameraX() {
        float half=w*300/h;
        return Math.max(half,Math.min(art.images.get("map00").getWidth()-half,center));
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (event.getActionMasked()==MotionEvent.ACTION_UP) {
            float x=cameraX()+(event.getX()/unit-w/2)*600/h, y=event.getY()/unit*600/h;
            double distance=44;
            int found=-1;
            for (int i=0;i<stops.size();i++) {
                GameFolder.Stop s=stops.get(i);
                double d=Math.hypot(x-s.x,y-s.y);
                if (d<distance) { distance=d; found=i; }
            }
            if (found>=0) select(found);
            performClick();
        }
        return true;
    }

    @Override public boolean performClick() { super.performClick(); return true; }

    @Override void scene(Canvas c,long t) {
        GameFolder.Stop current=stops.get(selected);
        center+=(current.x-center)*.25f;
        float mid=cameraX();
        int save=c.save();
        c.translate(w/2,0);
        c.scale(h/600,h/600);
        for (int i=2;i>=0;i--) {
            Bitmap layer=art.images.get("map0"+i);
            float factor=i==0 ? 1 : i==1 ? .8f : .5f;
            float offset=i==0 ? 0 : i==1 ? 138 : 722;
            float x=offset-layer.getWidth()/2f-(mid-layer.getWidth()/2f)*factor;
            c.drawBitmap(layer,Math.min(x,-w*300/h),0,paint);
        }
        c.translate(-mid,0);
        for (int i=0;i<dots.length;i+=2) draw(c,"dot",dots[i]-5,dots[i+1]-5,10,10);
        for (int i=0;i<stops.size();i++) {
            GameFolder.Stop s=stops.get(i);
            draw(c,i==selected || stars[i]>=0 ? "point_enable" : "point_disable",s.x-20,s.y-11,40,30);
            if (s.bonus) draw(c,"full_star",s.x-14,s.y-34,28,29);
            if (i==selected || stars[i]>=0) for (int j=0;j<3;j++) {
                draw(c,stars[i]>j ? "full_star" : "empty_star",s.x-30+j*21,s.y+23,20,21);
            }
        }
        draw(c,"flag_stock",current.x-7,current.y-101,18,110);
        Bitmap flag=art.images.get("flag_small");
        int frame=(int)(t/95%8);
        flagFrame.set(0,frame*21,flag.getWidth(),(frame+1)*21);
        flagArea.set(current.x,current.y-100,current.x+37,current.y-79);
        c.drawBitmap(flag,flagFrame,flagArea,paint);
        c.restoreToCount(save);
        draw(c,"left",0,top+99,44,bottom-top-169);
        draw(c,"right",w-45,top+99,45,bottom-top-169);
        draw(c,"top",0,top,w,101);
        slice(c,"bottom",0,142,0,bottom-76,142,76);
        slice(c,"bottom",142,315,142,bottom-76,w/2-227,76);
        slice(c,"bottom",315,485,w/2-85,bottom-76,170,76);
        slice(c,"bottom",485,660,w/2+85,bottom-76,w/2-225,76);
        slice(c,"bottom",660,804,w-140,bottom-76,144,76);
        draw(c,"score",left,top,166,44);
        draw(c,"map_star",right-115,top,115,44);
        art.font.draw(c,paint,balance,(int)left+45,(int)top+24);
        centered(c,art.font,starCount,right-45,top+21);
        centered(c,art.font,(current.bonus ? "BONUS " : "LEVEL ")+current.id,w/2,top+21);
        centered(c,art.font,art.labels.get(current.id),w/2,top+51);
    }
}
