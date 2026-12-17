package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.hardware.input.InputManager;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import java.io.IOException;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

/** Fixed-step gameplay runs on the same worker that owns the level. */
final class PlaySurface extends View {
    private final NativeLevel level;
    private final PlayHud hud;
    private final PlayAudio audio;
    private final Executor worker;
    private final Consumer<String> errors;
    private final Consumer<NativeLevel.Progress> reportProgress, onComplete;
    private final Runnable menu;
    private final String stage;
    private final PlaySave save;
    private NativeLevel.Progress lastSave; // Worker thread only.
    private final Paint paint = new Paint();
    private final Rect screen = new Rect();
    private final Runnable pump = this::pump;
    final PlayInput input=new PlayInput();
    private boolean running, busy, closed, jump, respawn, restart;
    private long clock;
    private NativeLevel.Progress progress;
    private Bitmap frame;
    private boolean halfDetail;
    private int slowFrames,fastFrames;
    // Two reusable frames: the worker fills one buffer while the other bitmap is on screen.
    private final int[][] buffers = new int[2][];
    private final Bitmap[] bitmaps = new Bitmap[2];
    private int slot,balance;

    PlaySurface(Context context, NativeLevel level, PlayHud hud, PlayAudio audio, String stage, PlaySave save, Executor worker,
                Consumer<String> errors, Consumer<NativeLevel.Progress> reportProgress,
                Consumer<NativeLevel.Progress> onComplete,Runnable menu) {
        super(context);
        this.level=level; this.worker=worker;
        this.errors=errors; this.hud=hud; this.audio=audio; this.reportProgress=reportProgress;
        this.stage=stage; this.save=save; this.onComplete=onComplete;
        this.menu=menu;
        paint.setFilterBitmap(true);
        setContentDescription("Playable level "+stage);
        setOnClickListener(v -> {
            if (!running) return;
            if (finished()) continueGame();
            else this.menu.run();
        });
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (event.getActionMasked()==MotionEvent.ACTION_DOWN && !finished()) {
            float touch=48*getResources().getDisplayMetrics().density;
            float scale=PlayHud.scale(getWidth()-getPaddingLeft()-getPaddingRight(),getHeight()-getPaddingTop()-getPaddingBottom());
            if (event.getX()<getWidth()-getPaddingRight()-Math.max(touch,114*scale) ||
                    event.getY()>getPaddingTop()+Math.max(touch,57*scale)) return false;
        }
        return super.onTouchEvent(event);
    }

    private boolean finished() { return progress!=null && progress.outcome!=NativeLevel.PLAYING; }
    private void continueGame() {
        if (progress.scored()) onComplete.accept(progress);
        else replay();
    }
    void replay() { restart=true; }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        getContext().getSystemService(InputManager.class).registerInputDeviceListener(input,null);
    }
    @Override protected void onDetachedFromWindow() {
        getContext().getSystemService(InputManager.class).unregisterInputDeviceListener(input);
        super.onDetachedFromWindow();
    }

    boolean handleKey(KeyEvent event) {
        return running && input.key(event,steeringVertically(),this::jump,menu);
    }
    boolean handleMotion(MotionEvent event) { return running && input.motion(event); }
    boolean steeringVertically() { return progress!=null && (progress.swimming() || progress.grip>=0); }
    void jump() {
        if (!running) return;
        if (finished()) continueGame();
        else jump=true;
    }
    void requestRespawn() {
        if (running && !finished()) {
            clearInput();
            respawn=true;
        }
    }

    void clearInput() {
        input.clear();
        jump=false;
    }

    void resumeGame() {
        if (closed || running) return;
        running=true;
        audio.resume();
        clock=SystemClock.uptimeMillis();
        postOnAnimation(pump);
    }
    void pauseGame() {
        running=respawn=restart=false;
        clearInput();
        audio.pause();
        removeCallbacks(pump);
    }
    void close() { closed=true; pauseGame(); audio.close(); }

    private void saveProgress(NativeLevel.Progress current,boolean force) {
        if (current.health==0 && current.outcome==NativeLevel.PLAYING) return;
        if (!force && lastSave!=null && current.checkpoint==lastSave.checkpoint &&
                current.lives==lastSave.lives && current.outcome==lastSave.outcome) return;
        try {
            save.write(stage,level);
            lastSave=current;
        } catch (IOException e) {
            post(() -> { if (!closed) errors.accept("Save failed: "+e.getMessage()); });
        }
    }

    void saveNow() {
        if (closed) return;
        worker.execute(() -> {
            try { saveProgress(level.progress(),true); }
            catch (IOException e) { post(() -> { if (!closed) errors.accept("Save failed: "+e.getMessage()); }); }
        });
    }

    @Override protected void onSizeChanged(int w,int h,int oldW,int oldH) {
        halfDetail=false;
        slowFrames=fastFrames=0;
    }

    // Use a smaller raster only after sustained slow draws. Don't crop the view or slow down simulation.
    private void adapt(long renderMs) {
        if (halfDetail) {
            fastFrames=renderMs<=4 ? fastFrames+1 : 0;
            if (fastFrames>=90) { halfDetail=false; slowFrames=fastFrames=0; }
        } else {
            slowFrames=Math.max(0,slowFrames+(renderMs>=18 ? 1 : -1));
            if (slowFrames>=8) { halfDetail=true; slowFrames=fastFrames=0; }
        }
    }

    private void pump() {
        if (!running || busy) return;
        if (getWidth()==0 || getHeight()==0) { postOnAnimation(pump); return; }
        float scale=Math.max(getWidth()/(float)Math.min(1200,level.mapWidth),
                getHeight()/(float)Math.min(getWidth()>getHeight() ? 600 : 800,level.mapHeight));
        int w=Math.max(1,Math.round(getWidth()/scale)), h=Math.max(1,Math.round(getHeight()/scale));
        long now=SystemClock.uptimeMillis();
        // Drop long stalls rather than injecting seconds of buffered movement after a pause.
        long elapsed=Math.min(120,now-clock);
        int ticks=(int)(elapsed/10);
        if (ticks==0 && frame!=null && !respawn && !restart) { postOnAnimation(pump); return; }
        clock=now-elapsed%10;
        final boolean pressed=ticks>0 && jump;
        if (ticks>0) jump=false;
        int direction=input.x(), vertical=input.y();
        boolean boosting=input.boost();
        final boolean retry=respawn, replay=restart;
        respawn=restart=false;
        final int target=slot;
        boolean half=halfDetail;
        int bw=half ? (w+1)/2 : w,bh=half ? (h+1)/2 : h;
        if (buffers[target]==null || bitmaps[target].getWidth()!=bw || bitmaps[target].getHeight()!=bh) {
            buffers[target]=new int[bw*bh];
            bitmaps[target]=Bitmap.createBitmap(bw,bh,Bitmap.Config.ARGB_8888);
        }
        final int[] pixels=buffers[target];
        final Bitmap next=bitmaps[target];
        busy=true;
        worker.execute(() -> {
            try {
                if (replay) level.restart();
                else if (retry) level.respawn();
                level.advance(retry || replay ? 0 : ticks,direction,vertical,!retry && !replay && pressed,boosting);
                NativeLevel.Progress nextProgress=level.progress();
                saveProgress(nextProgress,replay);
                int[] origin=level.cameraView(w,h);
                long started=SystemClock.uptimeMillis();
                level.renderInto(origin[0],origin[1],w,h,half,pixels);
                long renderMs=SystemClock.uptimeMillis()-started;
                post(() -> {
                    busy=false;
                    if (closed) return;
                    if (running) {
                        adapt(renderMs);
                        audio.play(nextProgress.sounds);
                    }
                    next.setPixels(pixels,0,bw,0,0,bw,bh);
                    frame=next;
                    slot=target^1;
                    invalidate();
                    boolean changed=progress==null || progress.score!=nextProgress.score || progress.coins!=nextProgress.coins ||
                            progress.starMask!=nextProgress.starMask || progress.checkpoint!=nextProgress.checkpoint ||
                            progress.treasure!=nextProgress.treasure || progress.secrets!=nextProgress.secrets ||
                            progress.lives!=nextProgress.lives || progress.health!=nextProgress.health ||
                            progress.outcome!=nextProgress.outcome || progress.airPermille/100!=nextProgress.airPermille/100 ||
                            progress.swimming()!=nextProgress.swimming();
                    progress=nextProgress;
                    if (changed) {
                        balance=save.money(stage,progress);
                        reportProgress.accept(progress);
                        String state=progress.outcome==NativeLevel.COMPLETE ? " Level complete. Tap to continue." :
                                progress.outcome==NativeLevel.GAME_OVER ? " Game over. Tap to play again." :
                                progress.timedOut() ? " Time is up. Tap for results." :
                                progress.outcome==NativeLevel.FAILED ? " Challenge failed. Tap to retry." : " Tap Menu to pause.";
                        setContentDescription("Playable level "+stage+". Money "+balance+". Coins "+progress.coins+
                                " of "+progress.totalCoins+". Stars "+progress.resultStars()+" of "+
                                (progress.bonus ? NativeLevel.Progress.BONUS_STARS : Integer.bitCount(progress.starSlots))+
                                ". Lives "+progress.lives+". Hearts "+progress.health+"."+
                                (progress.swimming() ? " Oxygen "+progress.airPermille/10+"%." : "")+state);
                    }
                    if (running) {
                        // If drawing already used a full frame, don't wait a second vsync to begin the next.
                        if (SystemClock.uptimeMillis()-now>=16) post(pump);
                        else postOnAnimation(pump);
                    }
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
            if (progress!=null) {
                int save=canvas.save();
                canvas.translate(getPaddingLeft(),getPaddingTop());
                hud.draw(canvas,getWidth()-getPaddingLeft()-getPaddingRight(),
                        getHeight()-getPaddingTop()-getPaddingBottom(),progress,balance);
                canvas.restoreToCount(save);
            }
        }
    }
}
