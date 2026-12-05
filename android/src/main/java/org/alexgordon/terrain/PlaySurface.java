package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.SystemClock;
import android.view.View;
import java.io.IOException;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/** Fixed-step gameplay runs on the same worker that owns the level. */
final class PlaySurface extends View {
    interface Hud { void update(int score, int checkpoint); }
    private final NativeLevel level;
    private final int[] world;
    private final Executor worker;
    private final Consumer<String> errors;
    private final Hud hud;
    private final Paint paint = new Paint();
    private final Rect screen = new Rect();
    private final Runnable pump = this::pump;
    private boolean running, busy, closed, left, right, jump, respawn;
    private long clock;
    private int score = -1, checkpoint = -1;
    private Bitmap frame;

    PlaySurface(Context context, NativeLevel level, int[] world, Executor worker,
                Consumer<String> errors, Hud hud) {
        super(context);
        this.level=level; this.world=world; this.worker=worker;
        this.errors=errors; this.hud=hud;
        paint.setFilterBitmap(false);
        setContentDescription("Playable level 1");
    }

    void holdLeft(boolean held) { left=held; }
    void holdRight(boolean held) { right=held; }
    void jump() { if (running) jump=true; }
    void requestRespawn() {
        if (running) {
            left=right=jump=false;
            respawn=true;
        }
    }

    void resumeGame() {
        if (closed || running) return;
        running=true;
        clock=SystemClock.uptimeMillis();
        postOnAnimation(pump);
    }
    void pauseGame() {
        running=left=right=jump=respawn=false;
        removeCallbacks(pump);
    }
    void close() { closed=true; pauseGame(); }

    private static int camera(float center,int low,int span,int visible) {
        if (span<=visible) return low+(span-visible)/2;
        return Math.max(low,Math.min(low+span-visible,Math.round(center-visible*.5f)));
    }

    private void pump() {
        if (!running || busy) return;
        if (getWidth()==0 || getHeight()==0) { postOnAnimation(pump); return; }
        float scale=Math.max(1f,Math.max(getResources().getDisplayMetrics().density, Math.max(getWidth(),getHeight())/800f));
        int w=(int)Math.ceil(getWidth()/scale), h=(int)Math.ceil(getHeight()/scale);
        long now=SystemClock.uptimeMillis();
        // Drop long stalls rather than injecting seconds of buffered movement after a pause.
        long elapsed=Math.min(120,now-clock);
        int ticks=(int)(elapsed/10);
        if (ticks==0 && frame!=null && !respawn) { postOnAnimation(pump); return; }
        clock=now-elapsed%10;
        final boolean pressed=ticks>0 && jump;
        if (ticks>0) jump=false;
        int direction=(right?1:0)-(left?1:0);
        final boolean retry=respawn;
        respawn=false;
        busy=true;
        worker.execute(() -> {
            try {
                if (retry) level.respawn();
                int points=level.advance(retry ? 0 : ticks,direction,!retry && pressed);
                int flag=level.checkpointNumber();
                float[] player=level.playerAnchor();
                int x=camera(player[0],world[0],world[2],w);
                int y=camera(player[1]-55,world[1],world[3],h);
                int[] pixels=level.render(x,y,w,h);
                Bitmap next=Bitmap.createBitmap(pixels,w,h,Bitmap.Config.ARGB_8888);
                post(() -> {
                    busy=false;
                    if (closed) return;
                    frame=next;
                    invalidate();
                    if (score!=points || checkpoint!=flag) {
                        score=points; checkpoint=flag; hud.update(points,flag);
                    }
                    if (running) postOnAnimation(pump);
                });
            } catch (IOException e) {
                post(() -> {
                    busy=false;
                    if (!closed) { close(); errors.accept("Play failed: "+e.getMessage()); }
                });
            }
        });
    }

    @Override protected void onDraw(Canvas canvas) {
        canvas.drawColor(0xff213142);
        if (frame!=null) {
            screen.set(0,0,getWidth(),getHeight());
            canvas.drawBitmap(frame,null,screen,paint);
        }
    }
}
