package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import java.util.Locale;

/**
 * The in-level HUD from data/game_menu.ini and the mnGame module of data/Resources.xml, laid out in the
 * original 800 x 600 screen space. Top elements keep their top edge; on a taller phone screen the bottom
 * strip stays anchored to the bottom edge.
 */
final class PlayHud {
    static final class Art {
        Bitmap money, stars, menu, livesStrip, levelPlate, heart, oxygenBack, oxygenFill;
        BitmapFont font, banner;
    }
    // Resources.xml level_up / game_over (FONT_STAGE); the continue line uses FONT_GENERAL. The original
    // says "click your left mouse button to continue"; the port asks for a tap instead.
    static final String COMPLETE="LEVEL COMPLETE!", GAME_OVER="GAME OVER!", CONTINUE="tap the screen to continue";
    // Footage 5:16: the headline settles from about twice its size in ~0.4 s.
    private static final int ZOOM_TICKS=40;
    private final Art art;
    private final String level;
    private final Paint paint=new Paint(Paint.FILTER_BITMAP_FLAG);
    private int lastMoney=-1;
    private String money;

    PlayHud(Art art, String level) {
        this.art=art; this.level=level;
    }

    private void text(Canvas canvas,String s,int x,int baseline) { art.font.draw(canvas,paint,s,x,baseline); }

    void draw(Canvas canvas,int width,int height,NativeLevel.Progress p) {
        if (p.score!=lastMoney) {
            money=String.format(Locale.ROOT,"%07d",p.score);
            lastMoney=p.score;
        }
        float scale=width/800f;
        int saved=canvas.save();
        canvas.scale(scale,scale);
        canvas.drawBitmap(art.money,0,0,paint);                     // [scores]
        text(canvas,money,45,24);
        canvas.drawBitmap(art.stars,360,0,paint);                   // [star]
        String stars=Integer.toString(p.starCount());
        text(canvas,stars,430-art.font.width(stars),24);
        canvas.drawBitmap(art.menu,686,0,paint);                    // mnGame sprMenu / btnMenu
        // SexyApp ButtonWidget centres the label in its 98 x 35 box at (706,9).
        int labelWidth=art.font.width("MENU");
        text(canvas,"MENU",706+(98-labelWidth)/2,9+(35+art.font.ascent-art.font.ascent/6-1)/2);
        canvas.restoreToCount(saved);

        saved=canvas.save();
        canvas.translate(0,height-600*scale);
        canvas.scale(scale,scale);
        canvas.drawBitmap(art.livesStrip,0,477,paint);              // [life]
        text(canvas,"x"+p.lives,75,572);
        for (int i=0;i<p.health;i++) canvas.drawBitmap(art.heart,132+17*i,561,paint); // [hit]
        if (p.swimming()) {
            canvas.drawBitmap(art.oxygenBack,230,544,paint);
            int bar=canvas.save();
            canvas.clipRect(278,570,278+art.oxygenFill.getWidth()*p.airPermille/1000,570+art.oxygenFill.getHeight());
            canvas.drawBitmap(art.oxygenFill,278,570,paint);
            canvas.restoreToCount(bar);
        }
        canvas.drawBitmap(art.levelPlate,676,557,paint);            // [level]
        text(canvas,level,770-art.font.width(level),590);
        canvas.restoreToCount(saved);
        if (p.outcome!=NativeLevel.PLAYING) banner(canvas,width,height,scale,p);
    }

    // Footage 5:16 (800 x 600): headline centred on x 400 with its baseline at 304; the continue line at 326.
    private void banner(Canvas canvas,int width,int height,float scale,NativeLevel.Progress p) {
        String headline=p.outcome==NativeLevel.COMPLETE ? COMPLETE : GAME_OVER;
        float t=Math.min(1f,p.outcomeTicks/(float)ZOOM_TICKS), grow=1+(1-t)*(1-t);
        int saved=canvas.save();
        canvas.translate(width/2f,height/2f+4*scale);
        canvas.scale(scale*grow,scale*grow);
        paint.setAlpha(Math.round(255*Math.min(1f,2*t)));
        art.banner.draw(canvas,paint,headline,-art.banner.width(headline)/2,0);
        paint.setAlpha(255);
        canvas.restoreToCount(saved);
        if (t<1) return;
        saved=canvas.save();
        canvas.translate(width/2f,height/2f+26*scale);
        canvas.scale(scale,scale);
        art.font.draw(canvas,paint,CONTINUE,-art.font.width(CONTINUE)/2,0);
        canvas.restoreToCount(saved);
    }
}
