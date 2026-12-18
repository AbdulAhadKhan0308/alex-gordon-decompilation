package org.alexgordon.terrain;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ActivityInfo;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.Button;
import java.util.ArrayList;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Runs against the installed app's selected or packaged data. */
public final class TerrainCheck extends Instrumentation {
    private boolean allCourses, testAudio, testControls, testJourney;
    private SharedPreferences journey;

    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        testJourney=args!=null && "true".equals(args.getString("journey"));
        allCourses=testJourney || (args!=null && "all".equals(args.getString("courses")));
        testAudio=args!=null && "true".equals(args.getString("audio"));
        testControls=allCourses || (args!=null && "true".equals(args.getString("controls")));
        start();
    }

    // The live activity must never write checkpoints or purchases to the selected player's preferences.
    @Override public Activity newActivity(ClassLoader cl,String name,Intent intent)
            throws InstantiationException,IllegalAccessException,ClassNotFoundException {
        if (journey!=null && name.equals(TerrainActivity.class.getName())) return new TerrainActivity() {
            @Override public SharedPreferences getSharedPreferences(String name,int mode) {
                return PREFS.equals(name) ? journey : super.getSharedPreferences(name,mode);
            }
        };
        return super.newActivity(cl,name,intent);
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

    private static Button findAction(View v,String label) {
        if (v instanceof Button && label.contentEquals(((Button)v).getText())) return (Button)v;
        if (v instanceof ViewGroup) {
            ViewGroup group=(ViewGroup)v;
            for (int i=0;i<group.getChildCount();i++) {
                Button found=findAction(group.getChildAt(i),label);
                if (found!=null) return found;
            }
        }
        return null;
    }

    private Rect await(String label) {
        long deadline=SystemClock.elapsedRealtime()+20000;
        AccessibilityNodeInfo root;
        do {
            root=getUiAutomation().getRootInActiveWindow();
            if (root!=null && getTargetContext().getPackageName().contentEquals(root.getPackageName())) {
                for (AccessibilityNodeInfo node:root.findAccessibilityNodeInfosByText(label)) {
                    if (!node.isVisibleToUser() || !node.isEnabled()) continue;
                    if (!label.equalsIgnoreCase(String.valueOf(node.getText())) &&
                            !String.valueOf(node.getContentDescription()).startsWith(label)) continue;
                    Rect rect=new Rect();
                    node.getBoundsInScreen(rect);
                    if (!rect.isEmpty()) return rect;
                }
            }
            SystemClock.sleep(50);
        } while (SystemClock.elapsedRealtime()<deadline);
        throw new AssertionError("Did not reach "+label+"; active: "+(root==null ? "no window" : root.getClassName()+
                " "+root.getContentDescription()+" "+root.getChildCount()+" children"));
    }

    private void tap(int x,int y) {
        long time=SystemClock.uptimeMillis();
        pointer(time,MotionEvent.ACTION_DOWN,x,y);
        pointer(time,MotionEvent.ACTION_UP,x,y);
    }

    private void pointer(long time,int action,int x,int y) {
        MotionEvent e=MotionEvent.obtain(time,SystemClock.uptimeMillis(),action,x,y,0);
        e.setSource(InputDevice.SOURCE_TOUCHSCREEN);
        try { sendPointerSync(e); } finally { e.recycle(); }
    }

    private int sampleRun(Activity activity) {
        Rect pad=await("Movement pad");
        AtomicInteger frames=new AtomicInteger();
        Window.OnFrameMetricsAvailableListener counter=(window,metrics,dropped) -> frames.incrementAndGet();
        Window window=activity.getWindow();
        window.addOnFrameMetricsAvailableListener(counter,new Handler(Looper.getMainLooper()));
        int x=pad.right-pad.width()/8,y=pad.centerY();
        long start=SystemClock.uptimeMillis();
        try {
            pointer(start,MotionEvent.ACTION_DOWN,x,y);
            SystemClock.sleep(2200);
        } finally {
            pointer(start,MotionEvent.ACTION_UP,x,y);
            window.removeOnFrameMetricsAvailableListener(counter);
        }
        return Math.round(1000f*frames.get()/(SystemClock.uptimeMillis()-start));
    }

    private void tap(String label) {
        Rect rect=await(label);
        tap(rect.centerX(),rect.centerY());
    }

    private void openPause(String id) {
        Rect screen=await("Playable level "+id+". Money");
        float scale=PlayHud.scale(screen.width(),screen.height());
        tap(screen.right-Math.round(50*scale),screen.top+Math.round(25*scale));
        await("Paused");
    }

    private void checkScene(Rect screen) {
        Bitmap image=getUiAutomation().takeScreenshot();
        PairReference.require(image!=null,"No game screenshot from Android");
        try {
            PairReference.require(image.getWidth()==screen.width() && image.getHeight()==screen.height(),
                    "Game is letterboxed inside the display");
            for (int x:new int[]{image.getWidth()/32,31*image.getWidth()/32}) {
                int transitions=0,previous=0;
                for (int i=1;i<=60;i++) {
                    int color=image.getPixel(x,image.getHeight()*(i+20)/100);
                    if (color!=previous) transitions++;
                    previous=color;
                }
                PairReference.require(transitions>20,"Blank panel instead of scenery at x="+x);
            }
        } finally { image.recycle(); }
    }

    private void resumeResult(GameFolder folder,PlaySave runs,PlaySave player,String id) throws Exception {
        await("Main menu");
        // Transfer an actual input-only clear into the isolated profile, through normal save validation.
        try (NativeLevel level=folder.load(id,true,null)) {
            runs.restore(id,level);
            PairReference.require(level.progress().outcome==NativeLevel.COMPLETE,"Missing replay clear "+id);
            player.write(id,level);
        }
        tap("PLAY");
        tap("Continue "+id);
        tap("TAP TO PLAY");
        tap("Playable level "+id+". Money");
    }

    private Rect orient(Activity activity,boolean landscape) throws Exception {
        ui(() -> {
            activity.setRequestedOrientation(landscape ? ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE :
                    ActivityInfo.SCREEN_ORIENTATION_PORTRAIT);
            return null;
        });
        long deadline=SystemClock.elapsedRealtime()+5000;
        do {
            Rect game=await("Playable level 1-1. Money");
            if ((game.width()>game.height())==landscape) {
                Rect screen=ui(() -> {
                    View root=activity.getWindow().getDecorView();
                    return new Rect(0,0,root.getWidth(),root.getHeight());
                });
                if (game.equals(screen) && game.contains(await("Movement pad")) && game.contains(await("Jump")) &&
                        game.contains(await("Boost"))) return game;
            }
            SystemClock.sleep(50);
        } while (SystemClock.elapsedRealtime()<deadline);
        throw new AssertionError("Gameplay did not cover the rotated display");
    }

    private String checkJourney(Activity activity,GameFolder folder,PlaySave runs,PlaySave player) throws Exception {
        tap("CHOOSE A PLAYER");
        tap("Player");
        tap("PLAY");
        await("Prologue");
        tap("SKIP");
        tap("TAP TO PLAY");
        await("Conversation");
        tap("SKIP");
        orient(activity,false);
        Rect game=orient(activity,true);
        int fps=sampleRun(activity);
        checkScene(game);
        openPause("1-1");
        tap("Levels");
        tap("Cancel");
        openPause("1-1");
        tap("Respawn");
        openPause("1-1");
        tap("Home");
        resumeResult(folder,runs,player,"1-1");
        await("Results 1-1");
        tap("NEXT");
        tap("OK");
        tap("MAP");
        await("Map 1-2");
        tap("MENU");
        resumeResult(folder,runs,player,"1-6");
        tap("NEXT");
        await("Amulet");
        tap("SKIP");
        await("Map 1-7");
        tap("MENU");
        resumeResult(folder,runs,player,"1-7");
        tap("NEXT");
        tap("YES");
        await("Map 1-8");
        long deadline=SystemClock.elapsedRealtime()+5000;
        while (player.needsStars(folder.route().stops.get("1-8"))) {
            PairReference.require(SystemClock.elapsedRealtime()<deadline,"Bonus was not unlocked");
            SystemClock.sleep(50);
        }
        tap("PLAY");
        tap("TAP TO PLAY");
        openPause("1-8");
        tap("Options");
        tap("Done");
        openPause("1-8");
        tap("Home");
        resumeResult(folder,runs,player,"1-9");
        tap("MENU");
        await("Main menu");
        int before=player.balance();
        tap("ISLAND");
        tap("House tier 1");
        tap("YES");
        await("House tier 2, 9000");
        PairReference.require(player.balance()==before-3000,"The wrong island price was charged");
        tap("MENU");
        resumeResult(folder,runs,player,"5-10");
        await("Epilogue");
        tap("SKIP");
        tap("TAP TO CONTINUE");
        tap("Close");
        await("Main menu");
        return "; journey: profiles, prologue, dialogue, "+game.width()+"x"+game.height()+
                " and portrait, results, amulet, map, stars, island, ending; run sample "+fps+" window fps";
    }

    private static void touch(View v, long down, int action, float x, float y) {
        MotionEvent e = MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,x,y,0);
        try { v.dispatchTouchEvent(e); } finally { e.recycle(); }
    }

    static void fingers(PlayDeck deck,long down,int action,float x,float y,boolean withJump) {
        int count=withJump ? 2 : 1;
        MotionEvent.PointerProperties[] pointers=new MotionEvent.PointerProperties[count];
        MotionEvent.PointerCoords[] points=new MotionEvent.PointerCoords[count];
        for (int i=0;i<count;i++) {
            ArrayList<View> found=new ArrayList<>();
            String label=i==0 ? "Movement pad" : "Jump";
            deck.findViewsWithText(found,label,i==0 ? View.FIND_VIEWS_WITH_CONTENT_DESCRIPTION : View.FIND_VIEWS_WITH_TEXT);
            PairReference.require(found.size()==1,"Missing touch control: "+label);
            View button=found.get(0);
            pointers[i]=new MotionEvent.PointerProperties();
            pointers[i].id=i;
            pointers[i].toolType=MotionEvent.TOOL_TYPE_FINGER;
            points[i]=new MotionEvent.PointerCoords();
            points[i].x=button.getLeft()+button.getWidth()*(i==0 ? x : .5f);
            points[i].y=button.getTop()+button.getHeight()*(i==0 ? y : .5f);
            points[i].pressure=1;
        }
        MotionEvent event=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,count,pointers,points,
                0,0,1,1,0,0,InputDevice.SOURCE_TOUCHSCREEN,0);
        try { PairReference.require(deck.dispatchTouchEvent(event),"Touch event was not handled: "+action); }
        finally { event.recycle(); }
    }

    static MotionEvent stick(float x,float y,float hatX,float hatY) {
        MotionEvent.PointerProperties pointer=new MotionEvent.PointerProperties();
        pointer.id=0;
        MotionEvent.PointerCoords point=new MotionEvent.PointerCoords();
        point.x=x; point.y=y;
        point.setAxisValue(MotionEvent.AXIS_HAT_X,hatX);
        point.setAxisValue(MotionEvent.AXIS_HAT_Y,hatY);
        long t=SystemClock.uptimeMillis();
        return MotionEvent.obtain(t,t,MotionEvent.ACTION_MOVE,1,new MotionEvent.PointerProperties[]{pointer},
                new MotionEvent.PointerCoords[]{point},0,0,1,1,42,0,InputDevice.SOURCE_JOYSTICK,0);
    }

    static KeyEvent button(int code,int action) {
        long t=SystemClock.uptimeMillis();
        return new KeyEvent(t,t,action,code,0,0,42,0,0,InputDevice.SOURCE_GAMEPAD);
    }

    // Mount the production controls above the viewer, using isolated test preferences, not the player's slot.
    private void checkControls(Activity activity,GameFolder folder,PlaySave save) throws Exception {
        ui(() -> { activity.setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE); return null; });
        try (NativeLevel level=folder.load("1-1",true,null);
             PlayAudio sound=new PlayAudio(activity,folder,folder.musicTrack("1-1",false),
                     activity.getSharedPreferences("replay-audio",Context.MODE_PRIVATE))) {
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
                while (!ui(() -> deck.getWidth()>deck.getHeight() && "1-1".equals(save.stage()))) {
                    PairReference.require(SystemClock.elapsedRealtime()<deadline,"Game controls did not start");
                    SystemClock.sleep(20);
                }
                ui(() -> {
                    View world=deck.getChildAt(0);
                    PairReference.require(world.getWidth()==deck.getWidth() && world.getHeight()==deck.getHeight(),
                            "The game left empty control panels");
                    for (int i=1;i<deck.getChildCount();i++)
                        PairReference.require(deck.getChildAt(i).getAlpha()<1,"Opaque on-screen control");
                    return null;
                });
                long down=SystemClock.uptimeMillis();
                int index=1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT;
                ui(() -> {
                    fingers(deck,down,MotionEvent.ACTION_DOWN,.5f,.5f,false);
                    fingers(deck,down,MotionEvent.ACTION_MOVE,.9f,.5f,false);
                    fingers(deck,down,MotionEvent.ACTION_POINTER_DOWN|index,.9f,.5f,true);
                    return null;
                });
                boolean jumped=false;
                while (SystemClock.uptimeMillis()-down<2500) {
                    float[] pos=ui(level::playerAnchor);
                    if (pos[0]>-5790 && pos[1]<-95) { jumped=true; break; }
                    SystemClock.sleep(15);
                }
                ui(() -> {
                    fingers(deck,down,MotionEvent.ACTION_POINTER_UP|index,.9f,.5f,true);
                    fingers(deck,down,MotionEvent.ACTION_CANCEL,.9f,.5f,false);
                    return null;
                });
                PairReference.require(jumped,"Jump did not start on press while the movement pad was held right");
                SystemClock.sleep(180);
                float[] released=ui(level::playerAnchor);
                SystemClock.sleep(180);
                PairReference.require(ui(level::playerAnchor)[0]==released[0],"Cancelled touch left Right held");
                ui(() -> {
                    PlaySurface surface=(PlaySurface)deck.getChildAt(0);
                    MotionEvent left=stick(-.85f,.05f,0,0);
                    try { PairReference.require(surface.handleMotion(left),"Joystick not handled"); }
                    finally { left.recycle(); }
                    surface.handleKey(button(KeyEvent.KEYCODE_BUTTON_A,KeyEvent.ACTION_DOWN));
                    surface.handleKey(button(KeyEvent.KEYCODE_BUTTON_A,KeyEvent.ACTION_UP));
                    return null;
                });
                deadline=SystemClock.elapsedRealtime()+1800;
                boolean moved=false;
                while (SystemClock.elapsedRealtime()<deadline) {
                    float[] pos=ui(level::playerAnchor);
                    if (pos[0]<released[0]-25 && pos[1]<released[1]-15) { moved=true; break; }
                    SystemClock.sleep(15);
                }
                PairReference.require(moved,"Left stick and gamepad jump did not move the player together");
                ui(() -> { ((PlaySurface)deck.getChildAt(0)).requestRespawn(); return null; });
                deadline=SystemClock.elapsedRealtime()+3000;
                while (!ui(() -> Math.abs(level.playerAnchor()[1]+33)<.001f && level.playerAnchor()[0]==-5831)) {
                    PairReference.require(SystemClock.elapsedRealtime()<deadline,"Player did not settle for pad flick");
                    SystemClock.sleep(15);
                }
                long flick=SystemClock.uptimeMillis();
                ui(() -> {
                    fingers(deck,flick,MotionEvent.ACTION_DOWN,.85f,.5f,false);
                    fingers(deck,flick,MotionEvent.ACTION_MOVE,.85f,.1f,false);
                    return null;
                });
                while (!ui(() -> level.playerAnchor()[0]>-5790 && level.playerAnchor()[1]<-95)) {
                    PairReference.require(SystemClock.uptimeMillis()-flick<2000,"Single-pointer run and jump failed");
                    SystemClock.sleep(15);
                }
                ui(() -> { fingers(deck,flick,MotionEvent.ACTION_UP,.85f,.1f,false); return null; });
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
        int jump,voice;
        try (NativeLevel level=folder.load("1-1",true,null)) {
            level.advance(12,1,true);
            jump=level.progress().sounds;
            PairReference.require(jump!=0,"Missing jump sound");
            level.restart();
            for (int i=0;i<11;i++) level.advance(12,1,false);
            voice=level.progress().sounds;
            PairReference.require(voice!=0 && level.progress().hint>=0,"Expected the first guide before the first coin");
        }
        SharedPreferences settings=ctx.getSharedPreferences("replay-audio",Context.MODE_PRIVATE);
        settings.edit().clear().apply();
        PlayAudio audio=new PlayAudio(ctx,folder,folder.musicTrack("1-1",false),settings);
        try {
            ui(() -> { audio.resume(); return null; });
            long deadline=SystemClock.elapsedRealtime()+5000;
            while (!ui(() -> audio.playingMusic() && audio.play(jump))) {
                PairReference.require(SystemClock.elapsedRealtime()<deadline,
                        "Music/effect did not start. Supply music and sound and enable both in MENU.");
                SystemClock.sleep(50);
            }
            ui(() -> {
                PairReference.require(!audio.play(voice),"Guide speech must be muted by default");
                audio.pause();
                PairReference.require(!audio.playingMusic() && !audio.play(jump),"Audio continued during pause");
                audio.resume();
                PairReference.require(audio.playingMusic(),"Music did not resume");
                audio.pause();
                settings.edit().putBoolean(PlayAudio.MUSIC,false).putBoolean(PlayAudio.EFFECTS,false)
                        .putBoolean(PlayAudio.GUIDE,true).apply();
                audio.resume();
                PairReference.require(!audio.playingMusic() && !audio.play(jump),"Guide enabled unrelated sounds");
                return null;
            });
            while (!ui(() -> audio.play(voice))) {
                PairReference.require(SystemClock.elapsedRealtime()<deadline,"Opt-in guide voice did not play");
                SystemClock.sleep(50);
            }
        } finally {
            ui(() -> { audio.close(); return null; });
            settings.edit().clear().apply();
        }
    }

    @Override public void onStart() {
        Bundle result = new Bundle();
        Activity launched = null;
        int code = Activity.RESULT_CANCELED;
        try {
            Context ctx = getTargetContext();
            String tree = ctx.getSharedPreferences(TerrainActivity.PREFS,Context.MODE_PRIVATE)
                    .getString(TerrainActivity.TREE,GameFolder.BUNDLED.toString());
            PairReference.require(!tree.equals(GameFolder.BUNDLED.toString()) || GameFolder.hasBundle(ctx.getAssets()),
                    "Choose the original data folder in the viewer first");
            GameFolder playFolder=new GameFolder(ctx,Uri.parse(tree));
            try (NativeLevel level = playFolder.load()) {
                int[] pixels = PairReference.check(level);
                Bitmap bmp = Bitmap.createBitmap(pixels,128,48,Bitmap.Config.ARGB_8888);
                try { bmp.getPixels(pixels,0,128,0,0,128,48); } finally { bmp.recycle(); }
                PairReference.checkAlpha(pixels);
            }
            PlaySave save=new PlaySave(ctx.getSharedPreferences("replay-test",Context.MODE_PRIVATE),Uri.parse(tree));
            NativeLevel.Progress cleared=PairReference.checkStages(playFolder,save);
            String coverage=allCourses ?
                    PairReference.checkRemaining(playFolder,save,cleared,getContext().getAssets().open("courses.txt")) :
                    "campaign replays through "+(playFolder.stages().contains("1-3") ? "1-3" : "1-2");
            if (testJourney) {
                journey=ctx.getSharedPreferences("journey-test",Context.MODE_PRIVATE);
                journey.edit().clear().putString(TerrainActivity.TREE,tree).commit();
            }
            Activity activity = startActivitySync(new Intent(ctx,TerrainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            launched = activity;
            if (testJourney) {
                PairReference.require(activity.getSharedPreferences(TerrainActivity.PREFS,Context.MODE_PRIVATE)==journey,
                        "Refusing to test with real saves");
                coverage+=checkJourney(activity,playFolder,save,new PlaySave(journey,Uri.parse(tree)));
            }
            long deadline = SystemClock.elapsedRealtime()+30000;
            TerrainView found;
            boolean checkedHome=false;
            do {
                found = ui(() -> find(activity.getWindow().getDecorView()));
                if (found != null) break;
                if (!checkedHome && ui(() -> findAction(activity.getWindow().getDecorView(),"OPTIONS")!=null)) {
                    tap("OPTIONS");
                    tap("Viewer");
                    checkedHome=true;
                }
                SystemClock.sleep(50);
            } while (SystemClock.elapsedRealtime()<deadline);
            final TerrainView v = found;
            PairReference.require(v!=null,"Viewer did not load the selected folder");
            if (testAudio) checkAudio(ctx,playFolder);
            if (testControls) checkControls(activity,playFolder,save);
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
            result.putString("result","PASS: "+(checkedHome ? "home, " : "")+"viewer, HUD, saves, swim, ropes, damage; "+coverage+
                    (testControls ? "; pad drag, multi-touch jump and cancel, gamepad events, single-pointer flick" : "")+
                    (testAudio ? "; audio start/pause/resume, opt-in guide" : ""));
        } catch (Exception | AssertionError e) {
            result.putString("result","FAIL: "+android.util.Log.getStackTraceString(e));
        } finally {
            if (launched != null) runOnMainSync(launched::finish);
            finish(code,result);
        }
    }
}
