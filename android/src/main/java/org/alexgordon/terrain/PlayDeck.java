package org.alexgordon.terrain;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;

/** Keep the full camera height in landscape by putting the controls beside the game. */
final class PlayDeck extends ViewGroup {
    private final PlaySurface game;
    private final ThumbPad pad;
    private final Button boost,jump;
    private boolean wide;

    PlayDeck(PlaySurface game) {
        super(game.getContext());
        this.game=game;
        setBackgroundColor(0xff142738);
        setMotionEventSplittingEnabled(true);
        addView(game);
        pad=new ThumbPad();
        addView(pad);
        boost=button("Boost",0xff77d7dd,0xff48aab8);
        jump=button("Jump",0xffffcb63,0xffee9e39);
        jump.setOnClickListener(v -> game.jump());
        boost.setOnClickListener(v -> {
            v.setActivated(!v.isActivated());
            game.input.holdBoost(v.isActivated());
        });
    }

    private int dp(int value) { return Math.round(value*getResources().getDisplayMetrics().density); }

    private GradientDrawable circle(int color) {
        GradientDrawable shape=new GradientDrawable();
        shape.setShape(GradientDrawable.OVAL);
        shape.setColor(color);
        shape.setStroke(dp(2),0x80ffffff);
        return shape;
    }

    private Button button(String label,int color,int pressed) {
        Button button=new Button(getContext());
        button.setText(label);
        button.setPadding(0,0,0,0);
        button.setAllCaps(false);
        button.setTextColor(0xff102639);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setTextSize(14);
        button.setSoundEffectsEnabled(false);
        StateListDrawable states=new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed},circle(pressed));
        states.addState(new int[]{android.R.attr.state_activated},circle(pressed));
        states.addState(new int[]{},circle(color));
        button.setBackground(states);
        button.setOnTouchListener((v,event) -> {
            int action=event.getActionMasked();
            if (action==MotionEvent.ACTION_DOWN) {
                v.setPressed(true);
                if (v==jump) v.performClick(); // Jump on contact, not after the thumb lifts.
                else game.input.holdBoost(true);
            } else if (action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) {
                v.setPressed(false);
                if (v==boost) game.input.holdBoost(v.isActivated());
            }
            return true;
        });
        addView(button);
        return button;
    }

    private final class ThumbPad extends View {
        private final Paint ink=new Paint(Paint.ANTI_ALIAS_FLAG);
        private int pointer=MotionEvent.INVALID_POINTER_ID;
        private float dx,dy;
        private boolean canFlick;

        ThumbPad() {
            super(PlayDeck.this.getContext());
            setContentDescription("Movement pad. Drag to steer. Slide up while running to jump. Tap to stop.");
            setClickable(true);
            setSoundEffectsEnabled(false);
            ink.setStrokeCap(Paint.Cap.ROUND);
        }

        void release() {
            pointer=MotionEvent.INVALID_POINTER_ID;
            canFlick=false;
            dx=dy=0;
            game.input.steer(0,0);
            invalidate();
        }

        @Override public boolean performClick() {
            release();
            super.performClick();
            return true;
        }

        @Override public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(info);
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_LEFT);
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_RIGHT);
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_UP);
            info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_DOWN);
        }

        @Override public boolean performAccessibilityAction(int action,android.os.Bundle args) {
            if (action==android.R.id.accessibilityActionScrollLeft) move(-1,0);
            else if (action==android.R.id.accessibilityActionScrollRight) move(1,0);
            else if (action==android.R.id.accessibilityActionScrollUp) move(0,-1);
            else if (action==android.R.id.accessibilityActionScrollDown) move(0,1);
            else return super.performAccessibilityAction(action,args);
            return true;
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            int action=event.getActionMasked();
            if (action==MotionEvent.ACTION_DOWN) pointer=event.getPointerId(0);
            if (action==MotionEvent.ACTION_UP && Math.abs(dx)<.2f && Math.abs(dy)<.2f) return performClick();
            if (action==MotionEvent.ACTION_CANCEL || action==MotionEvent.ACTION_UP ||
                    (action==MotionEvent.ACTION_POINTER_UP && event.getPointerId(event.getActionIndex())==pointer)) {
                release();
                return true;
            }
            int index=event.findPointerIndex(pointer);
            if (index<0) return true;
            move(2*event.getX(index)/getWidth()-1,2*event.getY(index)/getHeight()-1);
            return true;
        }

        private void move(float x,float y) {
            float length=Math.max(1f,(float)Math.hypot(x,y));
            dx=x/length; dy=y/length;
            game.input.steer(dx,dy);
            // A single finger (or mouse) can jump without dropping the running direction.
            if (Math.abs(dy)<.2f) canFlick=Math.abs(dx)>.35f;
            if (canFlick && dy<-.5f) {
                canFlick=false;
                if (Math.abs(dx)>.35f && !game.steeringVertically()) game.jump();
            }
            invalidate();
        }

        @Override protected void onDraw(Canvas canvas) {
            float r=getWidth()/2f;
            int saved=canvas.save();
            canvas.translate(r,r);
            canvas.scale(r/64,r/64);
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(0xff213e53);
            canvas.drawCircle(0,0,60,ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(2);
            ink.setColor(0xff63899e);
            canvas.drawCircle(0,0,60,ink);
            ink.setStrokeWidth(4);
            ink.setColor(0xffafced9);
            for (int i=0;i<4;i++) {
                canvas.drawLine(-7,-43,0,-50,ink);
                canvas.drawLine(0,-50,7,-43,ink);
                canvas.rotate(90);
            }
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(dx==0 && dy==0 ? 0xff7fcbd7 : 0xffffcb63);
            canvas.drawCircle(dx*36,dy*36,21,ink);
            canvas.restoreToCount(saved);
        }
    }

    private void resetControls() {
        pad.release();
        boost.setActivated(false);
        boost.setPressed(false);
        jump.setPressed(false);
        game.clearInput();
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (!focused) resetControls();
    }

    @Override protected void onSizeChanged(int w,int h,int oldW,int oldH) {
        super.onSizeChanged(w,h,oldW,oldH);
        if (w!=oldW || (w>h)!=(oldW>oldH)) resetControls();
    }

    private static void size(View view,int width,int height) {
        view.measure(MeasureSpec.makeMeasureSpec(width,MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height,MeasureSpec.EXACTLY));
    }

    @Override protected void onMeasure(int widthSpec,int heightSpec) {
        int w=MeasureSpec.getSize(widthSpec), h=MeasureSpec.getSize(heightSpec);
        int key=dp(48);
        wide=w>h && w>=6*key && h>=3*key;
        int side;
        if (wide) {
            int height=Math.min(h,(w-4*key)*3/4);
            int width=height*4/3;
            size(game,width,height);
            side=Math.min(dp(152),Math.min((w-width)/2,h));
        } else {
            side=Math.min(dp(136),Math.min(w/2,h/3));
            size(game,w,h-side);
        }
        size(pad,side,side);
        int big=Math.min(dp(80),Math.min(side*5/8,w/4));
        if (wide) big=Math.min(big,(h-dp(6))*5/9);
        int small=Math.max(Math.min(key,big),big*4/5);
        size(jump,big,big);
        size(boost,small,small);
        setMeasuredDimension(w,h);
    }

    private static void place(View view,int x,int y) {
        view.layout(x,y,x+view.getMeasuredWidth(),y+view.getMeasuredHeight());
    }

    @Override protected void onLayout(boolean changed,int left,int top,int right,int bottom) {
        int w=right-left, h=bottom-top;
        int side=pad.getMeasuredWidth(),big=jump.getMeasuredWidth(),small=boost.getMeasuredWidth();
        if (!wide) {
            place(game,0,0);
            int gap=Math.min(dp(16),(w-side-big-small)/3);
            place(pad,gap,h-side);
            place(boost,w-2*gap-small-big,h-side+(side-small)/3);
            place(jump,w-gap-big,h-big-(side-big)/3);
            return;
        }
        int margin=(w-game.getMeasuredWidth())/2;
        int edge=Math.min(dp(18),(h-side)/2);
        int x=Math.min(margin/2,side/2+dp(18));
        place(game,margin,(h-game.getMeasuredHeight())/2);
        place(pad,x-side/2,h-edge-side);
        int baseline=h-Math.min(edge,Math.max(0,h-big-small-dp(6)));
        place(boost,w-x-small/2-Math.min(dp(16),x-small/2),baseline-big-small-dp(6));
        place(jump,w-x-big/2+Math.min(dp(12),x-big/2),baseline-big);
    }
}
