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
    private final NativeLevel level;
    private final PlayHud hud;
    private final Executor worker;
    private final Consumer<String> errors;
    private final Consumer<NativeLevel.Progress> reportProgress;
    private final Paint paint = new Paint();
    private final Rect screen = new Rect();
    private final Runnable pump = this::pump;
    private boolean running, busy, closed, left, right, jump, respawn, restart;
    private long clock;
    private NativeLevel.Progress progress;
    private Bitmap frame;
    // Two reusable frames: the worker fills one buffer while the other bitmap is on screen.
    private final int[][] buffers = new int[2][];
    private final Bitmap[] bitmaps = new Bitmap[2];
    private int slot;

    PlaySurface(Context context, NativeLevel level, PlayHud hud, Executor worker,
                Consumer<String> errors, Consumer<NativeLevel.Progress> reportProgress) {
        super(context);
        this.level=level; this.worker=worker;
        this.errors=errors; this.hud=hud; this.reportProgress=reportProgress;
        paint.setFilterBitmap(false);
        setContentDescription("Playable level 1");
        // Port choice: after LEVEL COMPLETE! or GAME OVER! a tap replays the level (no stats dialog yet).
        setOnClickListener(v -> { if (finished()) restart=true; });
    }

    private boolean finished() { return progress!=null && progress.outcome!=NativeLevel.PLAYING; }

    void holdLeft(boolean held) { left=held; }
    void holdRight(boolean held) { right=held; }
    void jump() {
        if (!running) return;
        if (finished()) restart=true;
        else jump=true;
    }
    void requestRespawn() {
        if (running && !finished()) {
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
        running=left=right=jump=respawn=restart=false;
        removeCallbacks(pump);
    }
    void close() { closed=true; pauseGame(); }

    private void pump() {
        if (!running || busy) return;
        if (getWidth()==0 || getHeight()==0) { postOnAnimation(pump); return; }
        float scale=Math.max(1f,Math.max(getResources().getDisplayMetrics().density, Math.max(getWidth(),getHeight())/800f));
        int w=(int)Math.ceil(getWidth()/scale), h=(int)Math.ceil(getHeight()/scale);
        long now=SystemClock.uptimeMillis();
        // Drop long stalls rather than injecting seconds of buffered movement after a pause.
        long elapsed=Math.min(120,now-clock);
        int ticks=(int)(elapsed/10);
        if (ticks==0 && frame!=null && !respawn && !restart) { postOnAnimation(pump); return; }
        clock=now-elapsed%10;
        final boolean pressed=ticks>0 && jump;
        if (ticks>0) jump=false;
        int direction=(right?1:0)-(left?1:0);
        final boolean retry=respawn, replay=restart;
        respawn=restart=false;
        final int target=slot;
        if (buffers[target]==null || bitmaps[target].getWidth()!=w || bitmaps[target].getHeight()!=h) {
            buffers[target]=new int[w*h];
            bitmaps[target]=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888);
        }
        final int[] pixels=buffers[target];
        final Bitmap next=bitmaps[target];
        busy=true;
        worker.execute(() -> {
            try {
                if (replay) level.restart();
                else if (retry) level.respawn();
                level.advance(retry || replay ? 0 : ticks,direction,!retry && !replay && pressed);
                NativeLevel.Progress nextProgress=level.progress();
                int[] origin=level.cameraView(w,h);
                level.renderInto(origin[0],origin[1],w,h,pixels);
                post(() -> {
                    busy=false;
                    if (closed) return;
                    // On the UI thread, into the bitmap that is not on screen.
                    next.setPixels(pixels,0,w,0,0,w,h);
                    frame=next;
                    slot=target^1;
                    invalidate();
                    boolean changed=progress==null || progress.score!=nextProgress.score || progress.coins!=nextProgress.coins ||
                            progress.starMask!=nextProgress.starMask || progress.checkpoint!=nextProgress.checkpoint ||
                            progress.lives!=nextProgress.lives || progress.health!=nextProgress.health ||
                            progress.outcome!=nextProgress.outcome;
                    progress=nextProgress;
                    if (changed) {
                        reportProgress.accept(progress);
                        String state=progress.outcome==NativeLevel.COMPLETE ? " Level complete. Tap to play again." :
                                progress.outcome==NativeLevel.GAME_OVER ? " Game over. Tap to play again." : "";
                        setContentDescription("Playable level 1. Money "+progress.score+". Coins "+progress.coins+
                                " of "+progress.totalCoins+". Stars "+progress.starCount()+" of "+Integer.bitCount(progress.starSlots)+
                                ". Lives "+progress.lives+". Hearts "+progress.health+"."+state);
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
            if (progress!=null) hud.draw(canvas,getWidth(),getHeight(),progress);
        }
    }
}
