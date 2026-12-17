package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Canvas;
import java.util.Locale;

/** A completed course stays visible beneath the statistics panel. */
final class ResultScreen extends MenuScreen {
    private final Action menu,next,replay;
    private final String money,time,defeated,secrets,items;
    private final String[] starCounts;
    private final boolean bonus;
    private final int stars;

    ResultScreen(Context context,ScreenArt art,String stage,int balance,NativeLevel.Progress p,
                 Runnable home,Runnable proceed,Runnable retry) {
        super(context,art);
        setBackgroundColor(0x66000000);
        menu=action("btnMenu",home);
        next=action("btnNextLevel",proceed);
        replay=action("btnReplay",retry);
        money=String.format(Locale.ROOT,"%07d",balance);
        time=String.format(Locale.ROOT,"%d : %02d",p.seconds/60,p.seconds%60);
        defeated=p.defeated+" / "+p.totalEnemies;
        secrets=p.secrets+" / "+p.totalSecrets;
        items=p.required>0 ? "Treasure: "+p.treasure+" / "+p.required : "Coins: "+p.coins+" / "+p.totalCoins;
        bonus=p.bonus;
        stars=p.resultStars();
        int maximum=bonus ? NativeLevel.Progress.BONUS_STARS : Integer.bitCount(p.starSlots);
        starCounts=new String[stars+1];
        for (int i=0;i<=stars;i++) starCounts[i]=i+" / "+maximum;
        setContentDescription("Results "+stage+". Money "+money+". "+items+". Stars "+starCounts[stars]+
                ". Secrets "+secrets+". Enemies defeated "+defeated+". Time "+time);
    }

    private void button(Action button,String id) {
        ScreenArt.Piece p=art.layout.get(id);
        place(button,w/2-400+p.x,h/2-300+p.y,p.w,p.h);
    }

    @Override boolean animated(long elapsed) { return bonus && elapsed<stars*65L; }

    @Override void arrange() {
        button(menu,"btnMenu");
        button(next,"btnNextLevel");
        button(replay,"btnReplay");
    }

    private void field(Canvas c,String id,String value) {
        ScreenArt.Piece label=art.layout.get(id),box=art.layout.get(id+"Val");
        centered(c,art.small,art.labels.get(id),label.x+label.w/2f,label.y+8);
        centered(c,art.font,value,box.x+box.w/2f,box.y+12);
    }

    @Override void scene(Canvas c,long t) {
        c.translate(w/2-400,h/2-300);
        piece(c,"back");
        piece(c,"sprScoreIcon");
        piece(c,"sprTimeIcon");
        piece(c,"sprKillIcon");
        field(c,"txtScores",money);
        field(c,"txtTime",time);
        field(c,"txtMonsters",defeated);
        if (bonus) {
            int visible=(int)Math.min(stars,t/65);
            field(c,"txtStars",starCounts[visible]);
            for (int i=0;i<NativeLevel.Progress.BONUS_STARS;i++) {
                paint.setAlpha(i<visible ? 255 : 57);
                draw(c,"stats-star",249+i*9.4f,352,33,33);
            }
            paint.setAlpha(255);
        } else {
            piece(c,"sprStarsIcon");
            piece(c,"sprSecretsIcon");
            field(c,"txtStars",starCounts[stars]);
            field(c,"txtSecrets",secrets);
        }
        centered(c,art.small,items,400,bonus ? 203 : 220);
    }
}
