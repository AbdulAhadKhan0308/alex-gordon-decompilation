package org.alexgordon.terrain;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/** Runs on an Android device after the user has chosen the original data folder once. */
public final class TerrainCheck extends Instrumentation {
    private boolean allCourses, testAudio;
    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        allCourses=args!=null && "all".equals(args.getString("courses"));
        testAudio=args!=null && "true".equals(args.getString("audio"));
        start();
    }

    private <T> T ui(Callable<T> body) throws Exception {
        FutureTask<T> task = new FutureTask<>(body);
        runOnMainSync(task);
        return task.get(5, TimeUnit.SECONDS);
    }

    private static TerrainView find(View v) {
        if (v instanceof TerrainView) return (TerrainView)v;
        if (v instanceof ViewGroup) {
            ViewGroup g = (ViewGroup)v;
            for (int i=0; i<g.getChildCount(); i++) {
                TerrainView found = find(g.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
    }

    private static void touch(View v, long down, int action, float x, float y) {
        MotionEvent e = MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,x,y,0);
        try { v.dispatchTouchEvent(e); } finally { e.recycle(); }
    }

    private static void fingers(PlayDeck deck,long down,int action,String... labels) {
        MotionEvent.PointerProperties[] pointers=new MotionEvent.PointerProperties[labels.length];
        MotionEvent.PointerCoords[] points=new MotionEvent.PointerCoords[labels.length];
        for (int i=0;i<labels.length;i++) {
            ArrayList<View> found=new ArrayList<>();
            deck.findViewsWithText(found,labels[i],View.FIND_VIEWS_WITH_TEXT);
            PairReference.require(found.size()==1,"Missing touch control: "+labels[i]);
            View button=found.get(0);
            pointers[i]=new MotionEvent.PointerProperties();
            pointers[i].id=i;
            pointers[i].toolType=MotionEvent.TOOL_TYPE_FINGER;
            points[i]=new MotionEvent.PointerCoords();
            points[i].x=button.getLeft()+button.getWidth()/2f;
            points[i].y=button.getTop()+button.getHeight()/2f;
            points[i].pressure=1;
        }
        MotionEvent event=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,labels.length,pointers,points,
                0,0,1,1,0,0,InputDevice.SOURCE_TOUCHSCREEN,0);
        try { PairReference.require(deck.dispatchTouchEvent(event),"Touch event was not handled: "+action); }
        finally { event.recycle(); }
    }

    // Mount the production controls above the viewer, using isolated test preferences, not the player's slot.
    private void checkControls(Activity activity,GameFolder folder,PlaySave save) throws Exception {
        try (NativeLevel level=folder.load("1-1",true,null);
             PlayAudio sound=new PlayAudio(activity,folder,folder.musicTrack("1-1",false))) {
            PlayHud hud=folder.loadHud("1-1",level);
            String[] error={null};
            PlayDeck deck=ui(() -> {
                PlaySurface game=new PlaySurface(activity,level,hud,sound,"1-1",save,Runnable::run,
                        message -> error[0]=message,p -> {},p -> {},() -> {});
                PlayDeck view=new PlayDeck(game);
                activity.addContentView(view,new ViewGroup.LayoutParams(-1,-1));
                game.resumeGame();
                return view;
            });
            try {
                long deadline=SystemClock.elapsedRealtime()+5000;
                while (!ui(() -> deck.getWidth()>0 && "1-1".equals(save.stage()))) {
                    PairReference.require(SystemClock.elapsedRealtime()<deadline,"Game controls did not start");
                    SystemClock.sleep(20);
                }
                long down=SystemClock.uptimeMillis();
                ui(() -> {
                    fingers(deck,down,MotionEvent.ACTION_DOWN,"Right");
                    int index=1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT;
                    fingers(deck,down,MotionEvent.ACTION_POINTER_DOWN|index,"Right","Jump");
                    fingers(deck,down,MotionEvent.ACTION_POINTER_UP|index,"Right","Jump");
                    return null;
                });
                boolean jumped=false;
                while (SystemClock.uptimeMillis()-down<2500) {
                    float[] pos=ui(level::playerAnchor);
                    if (pos[0]>-5790 && pos[1]<-95) { jumped=true; break; }
                    SystemClock.sleep(15);
                }
                ui(() -> { fingers(deck,down,MotionEvent.ACTION_CANCEL,"Right"); return null; });
                PairReference.require(jumped,"Jump did not work while Right was held");
                SystemClock.sleep(180);
                float[] released=ui(level::playerAnchor);
                SystemClock.sleep(180);
                PairReference.require(ui(level::playerAnchor)[0]==released[0],"Cancelled touch left Right held");
                PairReference.require(error[0]==null,"Touch test: "+error[0]);
            } finally {
                ui(() -> {
                    ((PlaySurface)deck.getChildAt(0)).close();
                    ((ViewGroup)deck.getParent()).removeView(deck);
                    return null;
                });
            }
        }
    }

    private void checkAudio(Context ctx,GameFolder folder) throws Exception {
        PairReference.require("bonus".equals(folder.musicTrack("1-7",true)) &&
                "theme5".equals(folder.musicTrack("5-10",false)),"Wrong bonus or campaign music");
        int jump;
        try (NativeLevel level=folder.load("1-1",true,null)) {
            level.advance(12,1,true);
            jump=level.progress().sounds;
            PairReference.require(jump!=0,"Missing jump sound");
        }
        PlayAudio audio=new PlayAudio(ctx,folder,folder.musicTrack("1-1",false));
        try {
            ui(() -> { audio.resume(); return null; });
            long deadline=SystemClock.elapsedRealtime()+5000;
            while (!ui(() -> audio.playingMusic() && audio.play(jump))) {
                PairReference.require(SystemClock.elapsedRealtime()<deadline,
                        "Music/effect did not start. Supply music and sound and enable both in MENU.");
                SystemClock.sleep(50);
            }
            ui(() -> {
                audio.pause();
                PairReference.require(!audio.playingMusic() && !audio.play(jump),"Audio continued during pause");
                audio.resume();
                PairReference.require(audio.playingMusic(),"Music did not resume");
                return null;
            });
        } finally {
            ui(() -> { audio.close(); return null; });
        }
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        Activity launched = null;
        int code = Activity.RESULT_CANCELED;
        try {
            Context ctx = getTargetContext();
            String tree = ctx.getSharedPreferences(TerrainActivity.PREFS,Context.MODE_PRIVATE)
                    .getString(TerrainActivity.TREE,null);
            PairReference.require(tree != null,"Choose the original data folder in the viewer first");
            try (NativeLevel level = new GameFolder(ctx.getContentResolver(),Uri.parse(tree)).load()) {
                int[] pixels = PairReference.check(level);
                Bitmap bmp = Bitmap.createBitmap(pixels,128,48,Bitmap.Config.ARGB_8888);
                try { bmp.getPixels(pixels,0,128,0,0,128,48); } finally { bmp.recycle(); }
                PairReference.checkAlpha(pixels);
            }
            GameFolder playFolder=new GameFolder(ctx.getContentResolver(),Uri.parse(tree));
            PlaySave save=new PlaySave(ctx.getSharedPreferences("replay-test",Context.MODE_PRIVATE),Uri.parse(tree));
            NativeLevel.Progress cleared=PairReference.checkStages(playFolder,save);
            String coverage=allCourses ?
                    PairReference.checkRemaining(playFolder,save,cleared,getContext().getAssets().open("courses.txt")) :
                    "campaign replays through "+(playFolder.stages().contains("1-3") ? "1-3" : "1-2");
            Activity activity = startActivitySync(new Intent(ctx,TerrainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            launched = activity;
            long deadline = SystemClock.elapsedRealtime()+30000;
            TerrainView found;
            do {
                found = ui(() -> find(activity.getWindow().getDecorView()));
                if (found != null) break;
                SystemClock.sleep(50);
            } while (SystemClock.elapsedRealtime()<deadline);
            final TerrainView v = found;
            PairReference.require(v!=null,"Viewer did not load the selected folder");
            if (testAudio) checkAudio(ctx,playFolder);
            if (allCourses) checkControls(activity,playFolder,save);
            ui(() -> {
                v.focusPair();
                float before = v.centerX();
                long t = SystemClock.uptimeMillis();
                touch(v,t,MotionEvent.ACTION_DOWN,40,40);
                touch(v,t,MotionEvent.ACTION_MOVE,100,40);
                touch(v,t,MotionEvent.ACTION_UP,100,40);
                PairReference.require(v.centerX()<before,"Dragging did not pan the camera");
                return null;
            });
            code = Activity.RESULT_OK;
            result.putString("result","PASS: viewer, HUD, saves, swim, ropes, damage; "+coverage+
                    (allCourses ? "; multi-touch jump and cancel" : "")+
                    (testAudio ? "; audio start/pause/resume" : ""));
        } catch (Exception | AssertionError e) {
            result.putString("result","FAIL: "+android.util.Log.getStackTraceString(e));
        } finally {
            if (launched != null) runOnMainSync(launched::finish);
            finish(code,result);
        }
    }
}
