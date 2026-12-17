package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Canvas;
import java.util.Locale;
import java.util.function.Consumer;

final class IslandScreen extends MenuScreen {
    static final String[] NAMES={"House","Garden","Boat","Terrace"};
    private final Action menu,map;
    private final Action[] buy=new Action[ScreenArt.PARTS.length];
    private final int[] tiers=new int[buy.length];
    private final String balance;
    private float slotScale,barHeight,barTop;
    private boolean portrait;

    IslandScreen(Context context,ScreenArt art,PlaySave save,Runnable home,Runnable travel,
                 Consumer<ScreenArt.Upgrade> purchase) {
        super(context,art);
        setContentDescription("Island");
        balance=String.format(Locale.ROOT,"%07d",save.balance());
        menu=action("button_menu",home);
        map=action("button_next",travel);
        for (int i=0;i<buy.length;i++) {
            String part=ScreenArt.PARTS[i];
            int tier=save.upgrade(part);
            tiers[i]=tier;
            ScreenArt.Upgrade offer=art.offers.get(part);
            String button=offer==null ? "shop_gray" : save.balance()>=offer.cost ? "shop_green" : "shop_red";
            buy[i]=new Action("",art.images.get(button),1,art.font,() -> purchase.accept(offer));
            buy[i].setContentDescription(NAMES[i]+(offer==null ? " complete" : " tier "+offer.tier+", "+offer.cost));
            buy[i].setEnabled(offer!=null);
        }
    }

    @Override boolean animated(long elapsed) { return true; }

    @Override void arrange() {
        place(menu,right-114,top,114,57);
        portrait=bottom-top>=1000;
        slotScale=(right-left)/(portrait ? 312 : 800);
        barHeight=portrait ? 161 : 75*Math.min(slotScale,1.45f);
        barTop=portrait ? bottom-2*barHeight-122 : bottom-barHeight;
        for (int i=0;i<buy.length;i++) {
            ScreenArt.Piece p=art.layout.get("spr_btn_"+ScreenArt.PARTS[i]);
            float buttonHeight=barHeight*p.h/75;
            place(buy[i],slotX(i,p.x),slotY(i)+(barHeight-buttonHeight)/2,p.w*slotScale,buttonHeight);
        }
        if (portrait) place(map,w/2-130,bottom-119,260,116);
        else place(map,right-151*slotScale,barTop,151*slotScale,barHeight);
    }

    private float slotX(int index,int x) { return left+(x-(portrait && index>=2 ? 312 : 0))*slotScale; }
    private float slotY(int index) { return barTop+(portrait && index>=2 ? barHeight : 0); }

    @Override void scene(Canvas c,long t) {
        float sx=w/800,sy=portrait ? 1 : barTop/525;
        float offset=portrait ? Math.max(0,(barTop-525)*.46f) : 0;
        if (portrait) {
            rows(c,"sky",0,8,0,0,w,offset);
            for (float y=offset+600;y<h;y+=116) {
                int reflected=c.save();
                c.scale(1,-1,0,y+29);
                rows(c,"land00",403,461,0,y,w,58);
                c.restoreToCount(reflected);
                rows(c,"land00",403,461,0,y+58,w,58);
            }
        }
        int save=c.save();
        c.translate(0,offset);
        c.scale(sx,sy);
        piece(c,"back");
        draw(c,"menu_cloud1",-49+(float)Math.sin(t*.0002)*30,-offset*.6f,484,159);
        draw(c,"menu_cloud2",422+(float)Math.cos(t*.0002)*35,35-offset*.23f,349,89);
        if (tiers[1]==0) piece(c,"spr_land_back");
        else piece(c,"spr_"+ScreenArt.tier("land",tiers[1]));
        piece(c,"spr_water");
        c.restoreToCount(save);
        for (int i=0;i<tiers.length;i++) {
            if (i==1 || tiers[i]==0) continue;
            String key=ScreenArt.tier(ScreenArt.PARTS[i],tiers[i]);
            ScreenArt.Piece pos=art.layout.get("spr_"+key);
            float bob=i==2 ? 3*(float)Math.sin(t*.002) : 0;
            // Widen the coastline, but keep buildings and boats at their original proportions.
            float x=(pos.x+pos.w*.5f)*sx-pos.w*.5f;
            draw(c,key,x,offset+(pos.y+pos.h)*sy-pos.h+bob,pos.w,pos.h);
        }
        save=c.save();
        c.translate(0,offset);
        c.scale(sx,sy);
        piece(c,"spr_palm");
        c.restoreToCount(save);
        draw(c,"score",left,top,166,44);
        art.font.draw(c,paint,balance,(int)left+45,(int)top+24);
        draw(c,"menu_botton",right-114,top,114,57);
        if (portrait) {
            slice(c,"menu_bottom",0,312,left,barTop,right-left,barHeight);
            slice(c,"menu_bottom",312,624,left,barTop+barHeight,right-left,barHeight);
        } else draw(c,"menu_bottom",left,barTop,right-left,barHeight);
        for (int i=0;i<tiers.length;i++) {
            String part=ScreenArt.PARTS[i];
            ScreenArt.Piece slot=art.layout.get("spr_icon_"+part);
            String key="small_"+ScreenArt.tier(part,Math.min(tiers[i]+1,5));
            float x=slotX(i,slot.x)+40*slotScale, y=slotY(i);
            float scale=Math.min(slotScale,barHeight/75);
            draw(c,key,x-42*scale,y+3,84*scale,63*scale);
            ScreenArt.Upgrade offer=art.offers.get(part);
            save=c.save();
            c.translate(x,y+barHeight-10*scale);
            c.scale(scale,scale);
            centered(c,art.small,offer==null ? "MAX" : Integer.toString(offer.cost),0,0);
            c.restoreToCount(save);
        }
    }
}
