package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * The in-level HUD from data/game_menu.ini and the mnGame module of data/Resources.xml, laid out in the
 * original 800 x 600 screen space. Top elements keep their top edge; on a taller phone screen the bottom
 * strip stays anchored to the bottom edge.
 */
final class PlayHud {
    static final class Art {
        Bitmap money, stars, menu, livesStrip, levelPlate, heart, oxygenBack, oxygenFill;
        Bitmap time, treasure, hintPlate, bonusBoard, bonusIcons;
        String[] hints;
        String secretTitle, secretText, timeout, cleared=COMPLETE, clearedSecond;
        BitmapFont font, banner, bonusFont;
    }
    // Resources.xml level_up / game_over (FONT_STAGE); the continue line uses FONT_GENERAL. The original
    // says "click your left mouse button to continue"; the port asks for a tap instead.
    static final String COMPLETE="LEVEL COMPLETE!", GAME_OVER="GAME OVER!", CONTINUE="tap the screen to continue";
    // Footage 5:16: the headline settles from about twice its size in ~0.4 s.
    private static final int ZOOM_TICKS=40;
    private final Art art;
    private final String level;
    private final Paint paint=new Paint(Paint.FILTER_BITMAP_FLAG);
    private int lastMoney=-1, lastTime=-1, lastTreasure=-1;
    private String money, time, treasure;
    private final Rect icon=new Rect(), slot=new Rect();
    private final List<List<String>> lines=new ArrayList<>();

    PlayHud(Art art, String level) {
        this.art=art; this.level=level;
        for (String message:art.hints) lines.add(art.font.wrap(message,550));
    }

    private void text(Canvas canvas,String s,int x,int baseline) { art.font.draw(canvas,paint,s,x,baseline); }

    static float scale(int width,int height) { return Math.min(width/800f,height/540f); }

    void draw(Canvas canvas,int width,int height,NativeLevel.Progress p) {
        draw(canvas,width,height,p,p.score);
    }

    void draw(Canvas canvas,int width,int height,NativeLevel.Progress p,int balance) {
        if (width<=0 || height<=0) return;
        if (balance!=lastMoney) {
            money=String.format(Locale.ROOT,"%07d",balance);
            lastMoney=balance;
        }
        float scale=scale(width,height);
        float extra=width/scale-800;
        int saved=canvas.save();
        canvas.scale(scale,scale);
        canvas.drawBitmap(art.money,0,0,paint);                     // [scores]
        text(canvas,money,45,24);
        canvas.translate(extra/2,0);
        if (p.limit>0) {
            canvas.drawBitmap(art.time,170,0,paint);
            int remaining=Math.max(0,p.limit-p.seconds);
            if (remaining!=lastTime) {
                lastTime=remaining;
                time=String.format(Locale.ROOT,"%02d:%02d",remaining/60,remaining%60);
            }
            text(canvas,time,280,50);
        } else {
            canvas.drawBitmap(art.stars,360,0,paint);               // [star]
            String stars=Integer.toString(p.starCount());
            text(canvas,stars,430-art.font.width(stars),24);
        }
        if (p.required>0) {
            canvas.drawBitmap(art.treasure,430,0,paint);
            if (p.treasure!=lastTreasure) {
                lastTreasure=p.treasure;
                treasure=String.format(Locale.ROOT,"%02d/%02d",p.treasure,p.required);
            }
            text(canvas,treasure,550,50);
        }
        canvas.translate(-extra/2,0);
        if (art.bonusIcons!=null && p.outcome==NativeLevel.PLAYING) {
            int y=50;
            for (int i=0;i<art.bonusIcons.getHeight()/32;i++) {
                int seconds=p.bonusSeconds(i);
                if (seconds==0) continue;
                canvas.drawBitmap(art.bonusBoard,10,y,paint);
                icon.set(0,i*32,32,(i+1)*32);
                slot.set(22,y+8,54,y+40);
                canvas.drawBitmap(art.bonusIcons,icon,slot,paint);
                art.bonusFont.draw(canvas,paint,Integer.toString(seconds),82,y+30);
                y+=50;
            }
        }
        canvas.translate(extra,0);
        canvas.drawBitmap(art.menu,686,0,paint);                    // mnGame sprMenu / btnMenu
        // SexyApp ButtonWidget centres the label in its 98 x 35 box at (706,9).
        int labelWidth=art.font.width("MENU");
        text(canvas,"MENU",706+(98-labelWidth)/2,9+(35+art.font.ascent-art.font.ascent/6-1)/2);
        canvas.restoreToCount(saved);

        saved=canvas.save();
        canvas.translate(0,height-600*scale);
        canvas.scale(scale,scale);
        if (p.hint>=0 && p.outcome==NativeLevel.PLAYING) {
            canvas.translate(extra/2,0);
            canvas.drawBitmap(art.hintPlate,100,375,paint);
            int y=415;
            for (String line:lines.get(p.hint)) { text(canvas,line,126,y); y+=25; }
            canvas.translate(-extra/2,0);
        }
        canvas.drawBitmap(art.livesStrip,0,477,paint);              // [life]
        if (extra>0) {
            int line=canvas.save();
            // The rope stops at x=685 where the right level plate normally begins.
            canvas.clipRect(684,477,680+extra,600);
            for (float x=684;x<680+extra;x+=300) {
                int repeat=canvas.save();
                canvas.clipRect(x,477,x+300,600);
                canvas.drawBitmap(art.livesStrip,x-300,477,paint);
                canvas.restoreToCount(repeat);
            }
            canvas.restoreToCount(line);
        }
        text(canvas,"x"+p.lives,75,572);
        for (int i=0;i<p.health;i++) canvas.drawBitmap(art.heart,132+17*i,561,paint); // [hit]
        if (p.swimming()) {
            canvas.translate(extra/2,0);
            canvas.drawBitmap(art.oxygenBack,230,544,paint);
            int bar=canvas.save();
            canvas.clipRect(278,570,278+art.oxygenFill.getWidth()*p.airPermille/1000,570+art.oxygenFill.getHeight());
            canvas.drawBitmap(art.oxygenFill,278,570,paint);
            canvas.restoreToCount(bar);
            canvas.translate(-extra/2,0);
        }
        canvas.translate(extra,0);
        canvas.drawBitmap(art.levelPlate,676,557,paint);            // [level]
        text(canvas,level,770-art.font.width(level),590);
        canvas.restoreToCount(saved);
        if (p.secretTicks>0 && p.outcome==NativeLevel.PLAYING) {
            saved=canvas.save();
            canvas.translate(width/2f,height*.34f);
            canvas.scale(scale*.8f,scale*.8f);
            paint.setAlpha(Math.min(255,p.secretTicks*9));
            art.banner.draw(canvas,paint,art.secretTitle,-art.banner.width(art.secretTitle)/2,0);
            art.banner.draw(canvas,paint,art.secretText,-art.banner.width(art.secretText)/2,art.banner.ascent);
            paint.setAlpha(255);
            canvas.restoreToCount(saved);
        }
        if (p.outcome!=NativeLevel.PLAYING) banner(canvas,width,height,scale,p);
    }

    // Footage 5:16 (800 x 600): headline centred on x 400 with its baseline at 304; the continue line at 326.
    private void banner(Canvas canvas,int width,int height,float scale,NativeLevel.Progress p) {
        String headline=p.outcome==NativeLevel.COMPLETE ? art.cleared :
                p.timedOut() ? art.timeout : p.outcome==NativeLevel.FAILED ? "TRY AGAIN!" : GAME_OVER;
        String second=p.outcome==NativeLevel.COMPLETE ? art.clearedSecond : null;
        int line=second==null ? 0 : art.banner.ascent;
        float t=Math.min(1f,p.outcomeTicks/(float)ZOOM_TICKS), grow=1+(1-t)*(1-t);
        int saved=canvas.save();
        canvas.translate(width/2f,height/2f+4*scale);
        canvas.scale(scale*grow,scale*grow);
        paint.setAlpha(Math.round(255*Math.min(1f,2*t)));
        art.banner.draw(canvas,paint,headline,-art.banner.width(headline)/2,-line/2);
        if (second!=null) art.banner.draw(canvas,paint,second,-art.banner.width(second)/2,line/2);
        paint.setAlpha(255);
        canvas.restoreToCount(saved);
        if (t<1) return;
        saved=canvas.save();
        canvas.translate(width/2f,height/2f+(26+line/2)*scale);
        canvas.scale(scale,scale);
        art.font.draw(canvas,paint,CONTINUE,-art.font.width(CONTINUE)/2,0);
        canvas.restoreToCount(saved);
    }
}
