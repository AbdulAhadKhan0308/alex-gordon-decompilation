package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import java.io.IOException;
import java.util.Locale;

/** The money and level-star plates in the original 800-wide screen coordinate system. */
final class PlayHud {
    private final Bitmap bag, star, font;
    private final Rect[] digits=new Rect[10];
    private final Rect dest=new Rect();
    private final Paint paint=new Paint(Paint.FILTER_BITMAP_FLAG);
    private int lastMoney=-1;
    private String money;

    PlayHud(Bitmap bag, Bitmap star, Bitmap font) throws IOException {
        this.bag=bag; this.star=star; this.font=font;
        if (bag.getWidth()!=166 || bag.getHeight()!=44 || star.getWidth()!=107 || star.getHeight()!=43 ||
                font.getWidth()!=2170 || font.getHeight()!=25)
            throw new IOException("Unsupported money plate, star plate or FONT_GENERAL atlas dimensions");
        // Decimal glyphs 52-61 in PosterBodoniBT.txt, separated by one atlas pixel.
        int x=701;
        for (int i=0;i<digits.length;i++) {
            int width=i==1 ? 8 : i==4 ? 12 : 11;
            digits[i]=new Rect(x,0,x+width,24);
            x+=width+1;
        }
    }

    private void number(Canvas canvas,String text,int x,int baseline) {
        for (int i=0;i<text.length();i++) {
            int digit=text.charAt(i)-'0';
            if (digit==1 && i>0 && text.charAt(i-1)=='1') --x;
            int left=x+(digit==1 ? 1 : digit==4 ? -1 : 0);
            Rect src=digits[digit];
            dest.set(left,baseline-18,left+src.width(),baseline-18+src.height());
            canvas.drawBitmap(font,src,dest,paint);
            x+=11;
        }
    }

    void draw(Canvas canvas,int width,NativeLevel.Progress progress) {
        if (progress.score!=lastMoney) {
            money=String.format(Locale.ROOT,"%07d",progress.score);
            lastMoney=progress.score;
        }
        int saved=canvas.save();
        float scale=width/800f;
        canvas.scale(scale,scale);
        // game_menu.ini [scores] and [star]: top-left image origins, text baselines.
        canvas.drawBitmap(bag,0,0,paint);
        number(canvas,money,45,24);
        canvas.drawBitmap(star,360,0,paint);
        number(canvas,Integer.toString(progress.starCount()),430-11,24); // One right-aligned digit (0-3).
        canvas.restoreToCount(saved);
    }
}
