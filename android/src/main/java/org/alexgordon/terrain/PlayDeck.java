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

/** The world fills the display. Only touch targets are inset from the glass edges. */
final class PlayDeck extends ViewGroup {
    private final PlaySurface game;
    private final ThumbPad pad;
    private final Button boost,jump;

    PlayDeck(PlaySurface game) {
        super(game.getContext());
        this.game=game;
        setClipToPadding(false);
        setMotionEventSplittingEnabled(true);
        addView(game);
        pad=new ThumbPad();
        addView(pad);
        boost=button("Boost",0x99103948,0xdd157988);
        jump=button("Jump",0x992d251c,0xddc17a1d);
        jump.setOnClickListener(v -> game.jump());
        boost.setOnClickListener(v -> {
            v.setActivated(!v.isActivated());
            game.input.holdBoost(v.isActivated());
        });
    }

    void showControls(boolean show) {
        int visibility=show ? VISIBLE : INVISIBLE;
        if (pad.getVisibility()==visibility) return;
        resetControls();
        pad.setVisibility(visibility);
        jump.setVisibility(visibility);
        boost.setVisibility(visibility);
    }

    private int dp(int value) { return Math.round(value*getResources().getDisplayMetrics().density); }

    private GradientDrawable circle(int color) {
        GradientDrawable shape=new GradientDrawable();
        shape.setShape(GradientDrawable.OVAL);
        shape.setGradientType(GradientDrawable.LINEAR_GRADIENT);
        shape.setOrientation(GradientDrawable.Orientation.TOP_BOTTOM);
        shape.setColors(new int[]{color,color-0x25000000});
        shape.setStroke(dp(2),0xcafff2c7);
        return shape;
    }

    private Button button(String label,int color,int pressed) {
        Button button=new Button(getContext());
        button.setText(label);
        button.setPadding(0,0,0,0);
        button.setAllCaps(false);
        button.setTextColor(0xfffff8df);
        button.setShadowLayer(dp(2),0,dp(1),0xcc17120c);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setTextSize(13);
        button.setStateListAnimator(null);
        button.setAlpha(.75f);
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
                v.setAlpha(.94f);
                if (v==jump) v.performClick(); // Jump on contact, not after the thumb lifts.
                else game.input.holdBoost(true);
            } else if (action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) {
                v.setPressed(false);
                v.setAlpha(.75f);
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
            setAlpha(.68f);
            setContentDescription("Movement pad. Drag to steer. Slide up while running to jump. Tap to stop.");
            setClickable(true);
            setSoundEffectsEnabled(false);
            ink.setStrokeCap(Paint.Cap.ROUND);
        }

        void release() {
            pointer=MotionEvent.INVALID_POINTER_ID;
            setAlpha(.68f);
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
            if (action==MotionEvent.ACTION_DOWN) {
                pointer=event.getPointerId(0);
                setAlpha(.88f);
            }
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
            ink.setColor(0x80132731);
            canvas.drawCircle(0,0,60,ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(2);
            ink.setColor(0xcffff3d5);
            canvas.drawCircle(0,0,60,ink);
            ink.setStrokeWidth(4);
            ink.setColor(0xfffff5df);
            for (int i=0;i<4;i++) {
                canvas.drawLine(-7,-43,0,-50,ink);
                canvas.drawLine(0,-50,7,-43,ink);
                canvas.rotate(90);
            }
            ink.setStyle(Paint.Style.FILL);
            ink.setColor(dx==0 && dy==0 ? 0x99fff6dc : 0xd9ffcd71);
            canvas.drawCircle(dx*36,dy*36,19,ink);
            ink.setStyle(Paint.Style.STROKE);
            ink.setStrokeWidth(1.5f);
            ink.setColor(0xcffffae8);
            canvas.drawCircle(dx*36,dy*36,19,ink);
            canvas.restoreToCount(saved);
        }
    }

    private void resetControls() {
        pad.release();
        boost.setActivated(false);
        boost.setPressed(false);
        jump.setPressed(false);
        boost.setAlpha(.75f);
        jump.setAlpha(.75f);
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
        size(game,w,h);
        int width=Math.max(0,w-getPaddingLeft()-getPaddingRight());
        int height=Math.max(0,h-getPaddingTop()-getPaddingBottom());
        int side=Math.min(dp(124),Math.min(width*2/5,height*2/5));
        size(pad,side,side);
        int big=Math.min(dp(70),Math.min(side*2/3,width/5));
        int small=Math.max(Math.min(dp(48),big),big*4/5);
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
        place(game,0,0);
        game.setPadding(getPaddingLeft(),getPaddingTop(),getPaddingRight(),getPaddingBottom());
        int edge=Math.min(dp(18),w/24);
        int base=h-getPaddingBottom()-Math.min(dp(52),Math.min(h/6,w/11));
        int end=w-getPaddingRight()-edge;
        place(pad,getPaddingLeft()+edge,base-side);
        place(jump,end-big,base-big);
        place(boost,end-big-small-edge/2,base-small-big/2);
    }
}
