package org.alexgordon.terrain;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;
import java.io.IOException;
import java.util.concurrent.Executor;
import java.util.function.Consumer;

final class TerrainView extends View {
    private static final int MARGIN = 96;
    private final NativeLevel level;
    private final int[] bounds;
    private final Executor worker;
    private final Consumer<String> report;
    private final Paint paint = new Paint();
    private final RectF destination = new RectF();
    private float centerX, centerY, scale = 1, lastX, lastY;
    private int frameX, frameY, pointer = -1;
    private boolean busy, stopped;
    private Bitmap frame;

    TerrainView(Context context, NativeLevel level, int[] bounds, Executor worker, Consumer<String> report,
               float x, float y) {
        super(context);
        this.level = level;
        this.bounds = bounds;
        this.worker = worker;
        this.report = report;
        centerX = x;
        centerY = y;
        paint.setFilterBitmap(false);
        setContentDescription("Level 1 terrain. Drag to pan.");
    }

    float centerX() { return centerX; }
    float centerY() { return centerY; }
    void stop() { stopped = true; }

    void focusPair() {
        focusAt(-1344,-24);
    }

    void focusAt(float x, float y) {
        centerX = x;
        centerY = y;
        update();
    }

    @Override protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        scale = Math.max(1f, Math.max(getResources().getDisplayMetrics().density, Math.max(w,h)/1024f));
        update();
    }

    private static float clamp(float v, int low, int span, int visible) {
        if (visible >= span) return low + span/2f;
        return Math.max(low + visible/2f, Math.min(low + span - visible/2f, v));
    }

    private void update() {
        if (stopped || getWidth() <= 0 || getHeight() <= 0) return;
        int w = (int)Math.ceil(getWidth()/scale), h = (int)Math.ceil(getHeight()/scale);
        centerX = clamp(centerX, bounds[0], bounds[2], w);
        centerY = clamp(centerY, bounds[1], bounds[3], h);
        invalidate();
        int left = (int)Math.floor(centerX - w/2f), top = (int)Math.floor(centerY - h/2f);
        if (busy || (frame != null && left >= frameX && top >= frameY &&
                left + w <= frameX + frame.getWidth() && top + h <= frameY + frame.getHeight())) return;
        // Overscan keeps small drags responsive; at most one render is queued.
        int x = left - MARGIN, y = top - MARGIN, fw = w + 2*MARGIN, fh = h + 2*MARGIN;
        busy = true;
        worker.execute(() -> {
            try {
                int[] argb = level.render(x, y, fw, fh);
                Bitmap bitmap = Bitmap.createBitmap(argb, fw, fh, Bitmap.Config.ARGB_8888);
                post(() -> {
                    if (stopped) return;
                    frame = bitmap;
                    frameX = x;
                    frameY = y;
                    busy = false;
                    update();
                });
            } catch (IOException e) {
                post(() -> {
                    if (!stopped) { stopped = true; report.accept("Render failed: " + e.getMessage()); }
                });
            }
        });
    }

    @Override protected void onDraw(Canvas canvas) {
        canvas.drawColor(0xff213142);
        if (frame == null) return;
        float left = getWidth()/2f + (frameX-centerX)*scale;
        float top = getHeight()/2f + (frameY-centerY)*scale;
        destination.set(left, top, left + frame.getWidth()*scale, top + frame.getHeight()*scale);
        canvas.drawBitmap(frame, null, destination, paint);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            pointer = e.getPointerId(0);
            lastX = e.getX(); lastY = e.getY();
        } else if (action == MotionEvent.ACTION_MOVE) {
            int i = e.findPointerIndex(pointer);
            if (i >= 0) {
                float x = e.getX(i), y = e.getY(i);
                centerX -= (x-lastX)/scale; centerY -= (y-lastY)/scale;
                lastX = x; lastY = y;
                update();
            }
        } else if (action == MotionEvent.ACTION_POINTER_UP && e.getPointerId(e.getActionIndex()) == pointer) {
            int i = e.getActionIndex() == 0 ? 1 : 0;
            pointer = e.getPointerId(i);
            lastX = e.getX(i); lastY = e.getY(i);
        } else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            pointer = -1;
            if (action == MotionEvent.ACTION_UP) performClick();
        }
        return true;
    }

    @Override public boolean performClick() { super.performClick(); return true; }
}
