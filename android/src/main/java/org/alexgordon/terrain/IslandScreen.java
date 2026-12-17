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

    @Override void arrange() {
        place(menu,right-114,top,114,57);
        float unit=(right-left)/800;
        float height=75*Math.min(unit,1.45f);
        for (int i=0;i<buy.length;i++) {
            ScreenArt.Piece p=art.layout.get("spr_btn_"+ScreenArt.PARTS[i]);
            place(buy[i],left+p.x*unit,bottom-height,p.w*unit,height);
        }
        place(map,right-151*unit,bottom-height,151*unit,height);
    }

    @Override void scene(Canvas c,long t) {
        float sx=w/800,sy=h/600;
        int save=c.save();
        c.scale(sx,sy);
        piece(c,"back");
        draw(c,"menu_cloud1",-49+(float)Math.sin(t*.0002)*30,0,484,159);
        draw(c,"menu_cloud2",422+(float)Math.cos(t*.0002)*35,35,349,89);
        if (tiers[1]==0) piece(c,"spr_land_back");
        else piece(c,"spr_"+ScreenArt.tier("land",tiers[1]));
        piece(c,"spr_water");
        for (int i=0;i<tiers.length;i++) {
            if (i==1 || tiers[i]==0) continue;
            String key=ScreenArt.tier(ScreenArt.PARTS[i],tiers[i]);
            ScreenArt.Piece pos=art.layout.get("spr_"+key);
            float bob=i==2 ? 3*(float)Math.sin(t*.002) : 0;
            draw(c,key,pos.x,pos.y+bob,pos.w,pos.h);
        }
        piece(c,"spr_palm");
        c.restoreToCount(save);
        draw(c,"score",left,top,166,44);
        art.font.draw(c,paint,balance,(int)left+45,(int)top+24);
        draw(c,"menu_botton",right-114,top,114,57);
        float width=(right-left)/800, height=75*Math.min(width,1.45f);
        draw(c,"menu_bottom",0,bottom-height,w,height+h-bottom);
        for (int i=0;i<tiers.length;i++) {
            String part=ScreenArt.PARTS[i];
            ScreenArt.Piece slot=art.layout.get("spr_icon_"+part);
            String key="small_"+ScreenArt.tier(part,Math.min(tiers[i]+1,5));
            float x=left+slot.x*width;
            draw(c,key,x,bottom-height*.94f,80*width,.9f*height);
            ScreenArt.Upgrade offer=art.offers.get(part);
            centered(c,art.small,offer==null ? "MAX" : Integer.toString(offer.cost),x+40*width,bottom-10);
        }
    }
}
