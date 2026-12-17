package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.RectF;
import android.os.SystemClock;
import android.view.MotionEvent;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/** Pan the local map to the selected stop, without changing the campaign's numeric order. */
final class TravelScreen extends MenuScreen {
    private final List<GameFolder.Stop> stops=new ArrayList<>();
    private final int[] dots,stars;
    private final boolean[] active;
    private final String[] rewards;
    private final Action home,play,island,prev,next;
    private final String balance;
    private final boolean shopTip;
    private String starCount;
    private final Rect flagFrame=new Rect();
    private final RectF flagArea=new RectF();
    private int selected;
    private float center;
    private float actorX,actorY,fromX,fromY;
    private long walkingSince,paidSince;
    private GameFolder.Stop paid;
    private String title;

    TravelScreen(Context context,ScreenArt art,GameFolder.Route route,List<String> installed,
                 PlaySave save,String target,Runnable menu,Consumer<String> shop,Consumer<String> start) {
        super(context,art);
        dots=route.dots;
        for (GameFolder.Stop stop:route.stops.values()) if (installed.contains(stop.id)) {
            if (stop.id.equals(target)) selected=stops.size();
            stops.add(stop);
        }
        if (stops.isEmpty()) throw new IllegalArgumentException("No local stages on the map");
        stars=new int[stops.size()];
        active=new boolean[stops.size()];
        rewards=new String[stops.size()];
        for (int i=0;i<stops.size();i++) {
            GameFolder.Stop stop=stops.get(i);
            stars[i]=save.stars(stop.id);
            active[i]=save.reachable(stop) && !save.needsStars(stop);
            if (stop.bonus) rewards[i]=Math.max(0,stars[i])+"/"+NativeLevel.Progress.BONUS_STARS;
        }
        starCount=Integer.toString(save.starBalance(route));
        balance=String.format(Locale.ROOT,"%07d",save.balance());
        shopTip=art.offers.values().stream().anyMatch(offer -> offer.cost<=save.balance());
        home=action("btnMenu",menu);
        island=action("btnTrophy",() -> shop.accept(stops.get(selected).id));
        play=new Action(art.labels.get("btnPlay"),null,1,art.font,() -> start.accept(stops.get(selected).id));
        prev=action("btnPrev",() -> select(selected-1));
        next=action("btnNext",() -> select(selected+1));
        prev.setContentDescription("Previous level");
        next.setContentDescription("Next level");
        actorX=center=stops.get(selected).x;
        actorY=stops.get(selected).y;
        select(selected);
    }

    void unlock(GameFolder.Stop stop,int remaining) {
        int i=stops.indexOf(stop);
        if (i<0) throw new IllegalArgumentException("Purchased level is not on this map");
        active[i]=true;
        starCount=Integer.toString(remaining);
        paid=stop;
        paidSince=SystemClock.uptimeMillis();
        select(i);
    }

    private void select(int i) {
        fromX=actorX;
        fromY=actorY;
        selected=(i+stops.size())%stops.size();
        GameFolder.Stop stop=stops.get(selected);
        walkingSince=SystemClock.uptimeMillis();
        title=art.labels.get("stage")+" "+stop.area+" "+art.labels.get("level")+" "+stop.stage;
        String status=active[selected] ? "" : stop.cost>0 ? ", "+stop.cost+" stars" : ", locked";
        setContentDescription("Map "+stop.id+": "+art.labels.get(stop.id)+status);
        invalidate();
    }

    @Override boolean animated(long elapsed) { return true; }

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

    private void strip(Canvas c,String id,int frames,int index,float x,float y,float width,float height) {
        Bitmap bitmap=art.images.get(id);
        int step=bitmap.getHeight()/frames;
        flagFrame.set(0,index*step,bitmap.getWidth(),(index+1)*step);
        flagArea.set(x,y,x+width,y+height);
        c.drawBitmap(bitmap,flagFrame,flagArea,paint);
    }

    @Override void scene(Canvas c,long t) {
        GameFolder.Stop current=stops.get(selected);
        long now=SystemClock.uptimeMillis();
        float travel=Math.min(1f,(now-walkingSince)/750f);
        boolean walking=travel<1 && (current.x!=fromX || current.y!=fromY);
        actorX=fromX+(current.x-fromX)*travel;
        actorY=fromY+(current.y-fromY)*travel;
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
            if (s.bonus && (!active[i] || (s==paid && now-paidSince<800)))
                strip(c,active[i] ? "point_bonus2" : "point_bonus1",10,(int)(t/110%10),s.x-23,s.y-52,46,72);
            else draw(c,active[i] ? "point_enable" : "point_disable",s.x-20,s.y-11,40,30);
            if (!active[i]) continue;
            if (s.bonus) {
                draw(c,stars[i]>0 ? "full_star" : "empty_star",s.x-36,s.y+23,20,21);
                art.font.draw(c,paint,rewards[i],s.x-15,s.y+40);
            } else for (int j=0;j<3;j++) {
                draw(c,stars[i]>j ? "full_star" : "empty_star",s.x-31+j*22,s.y+23,20,21);
            }
        }
        draw(c,"flag_stock",current.x-13,current.y-101,26,111);
        strip(c,"flag_small",8,(int)(t/95%8),current.x,current.y-100,37,21);
        if (active[selected]) {
            int actor=c.save();
            if (current.x<fromX) c.scale(-1,1,actorX,actorY);
            if (walking) strip(c,"running",15,(int)(t/47%15),actorX-20,actorY-70,40,75);
            else strip(c,"traveler",10,(int)(t/75%10),current.x-19,current.y-70,33,73);
            c.restoreToCount(actor);
        }
        c.restoreToCount(save);
        draw(c,"left",0,top+99,44,bottom-top-169);
        draw(c,"right",w-45,top+99,45,bottom-top-169);
        slice(c,"top",0,36,0,top,36,101);
        slice(c,"top",36,136,36,top,w/2-302,101);
        slice(c,"top",136,668,w/2-266,top,532,101);
        slice(c,"top",668,768,w/2+266,top,w/2-302,101);
        slice(c,"top",768,804,w-36,top,36,101);
        slice(c,"bottom",0,142,0,bottom-76,142,76);
        slice(c,"bottom",142,315,142,bottom-76,w/2-227,76);
        slice(c,"bottom",315,485,w/2-85,bottom-76,170,76);
        slice(c,"bottom",485,660,w/2+85,bottom-76,w/2-225,76);
        slice(c,"bottom",660,804,w-140,bottom-76,144,76);
        draw(c,"score",left,top,166,44);
        draw(c,"map_star",right-115,top,115,44);
        art.font.draw(c,paint,balance,(int)left+45,(int)top+24);
        centered(c,art.font,starCount,right-45,top+21);
        centered(c,art.font,title,w/2,top+21);
        centered(c,art.small,art.labels.get(current.id),w/2,top+52);
        if (shopTip && t<4400 && paid==null) {
            draw(c,"shop_tip",right-304,bottom-113,288,71);
            centered(c,art.font,"Visit your island",right-160,bottom-92);
            centered(c,art.font,"to buy upgrades",right-160,bottom-72);
        }
        if (paid!=null) {
            float x=w/2+(paid.x-mid)*h/600,y=paid.y*h/600;
            for (int i=0;i<7;i++) {
                float u=(now-paidSince-95*i)/740f;
                if (u<0 || u>=1) continue;
                float px=right-65+(x-right+65)*u;
                float py=top+20+(y-top-20)*u-42*(float)Math.sin(u*Math.PI);
                draw(c,"superstar",px-32,py-32,64,64);
            }
            if (now-paidSince>1350) paid=null;
        }
    }
}
