package org.alexgordon.terrain;

import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import java.util.function.Consumer;

/** Keep the full camera height in landscape by putting the controls beside the game. */
final class PlayDeck extends ViewGroup {
    private final PlaySurface game;
    private final Button[] controls;
    private boolean wide;

    PlayDeck(PlaySurface game) {
        super(game.getContext());
        this.game=game;
        setBackgroundColor(0xff213142);
        setMotionEventSplittingEnabled(true);
        addView(game);
        controls=new Button[]{hold("Left",game::holdLeft),hold("Right",game::holdRight),
                hold("Up",game::holdUp),hold("Down",game::holdDown),hold("Boost",game::holdBoost),button("Jump")};
        controls[5].setOnClickListener(v -> game.jump());
    }

    private Button button(String label) {
        Button button=new Button(getContext());
        button.setText(label);
        button.setPadding(0,0,0,0);
        button.setAllCaps(false);
        button.setTextSize(12);
        addView(button);
        return button;
    }

    private Button hold(String label,Consumer<Boolean> control) {
        Button button=button(label);
        button.setOnTouchListener((v,e) -> {
            int action=e.getActionMasked();
            if (action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) {
                boolean held=action==MotionEvent.ACTION_DOWN;
                control.accept(held);
                v.setPressed(held);
                if (action==MotionEvent.ACTION_UP) v.performClick();
            }
            return true;
        });
        return button;
    }

    private static void size(View view,int width,int height) {
        view.measure(MeasureSpec.makeMeasureSpec(width,MeasureSpec.EXACTLY),
                MeasureSpec.makeMeasureSpec(height,MeasureSpec.EXACTLY));
    }

    @Override protected void onMeasure(int widthSpec,int heightSpec) {
        int w=MeasureSpec.getSize(widthSpec), h=MeasureSpec.getSize(heightSpec);
        int key=Math.round(48*getResources().getDisplayMetrics().density);
        wide=w>h && w>=6*key && h>=3*key;
        if (wide) {
            int height=Math.min(h,(w-4*key)*3/4);
            int width=height*4/3;
            size(game,width,height);
            int side=Math.min(Math.min((w-width)/4,h/3),key*3/2);
            for (int i=0;i<controls.length;i++) size(controls[i],i<4 ? side : side*3/2,side);
        } else {
            int bar=Math.min(key,h);
            size(game,w,h-bar);
            for (int i=0;i<controls.length;i++)
                size(controls[i],(i+1)*w/controls.length-i*w/controls.length,bar);
        }
        setMeasuredDimension(w,h);
    }

    private static void place(View view,int x,int y) {
        view.layout(x,y,x+view.getMeasuredWidth(),y+view.getMeasuredHeight());
    }

    @Override protected void onLayout(boolean changed,int left,int top,int right,int bottom) {
        int w=right-left, h=bottom-top;
        if (!wide) {
            place(game,0,0);
            for (int i=0;i<controls.length;i++) place(controls[i],i*w/controls.length,game.getMeasuredHeight());
            return;
        }
        int margin=(w-game.getMeasuredWidth())/2, side=controls[0].getMeasuredWidth();
        int x=margin/2,y=(h-side)/2;
        place(game,margin,(h-game.getMeasuredHeight())/2);
        place(controls[0],x-side,y);
        place(controls[1],x,y);
        place(controls[2],x-side/2,y-side);
        place(controls[3],x-side/2,y+side);
        place(controls[4],w-x-controls[4].getMeasuredWidth()/2,h/2-side);
        place(controls[5],w-x-controls[5].getMeasuredWidth()/2,h/2);
    }
}
