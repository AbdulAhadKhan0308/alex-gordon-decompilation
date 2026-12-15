package org.alexgordon.terrain;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/** Runs on an Android device after the user has chosen the original data folder once. */
public final class TerrainCheck extends Instrumentation {
    private boolean allCourses;
    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        allCourses=args!=null && "all".equals(args.getString("courses"));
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
            result.putString("result","PASS: viewer, HUD, saves, swim, ropes, damage; "+coverage);
        } catch (Exception | AssertionError e) {
            result.putString("result","FAIL: "+android.util.Log.getStackTraceString(e));
        } finally {
            if (launched != null) runOnMainSync(launched::finish);
            finish(code,result);
        }
    }
}
