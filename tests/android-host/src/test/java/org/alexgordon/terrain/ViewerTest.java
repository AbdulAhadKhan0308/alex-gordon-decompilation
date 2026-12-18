package org.alexgordon.terrain;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.net.Uri;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.provider.DocumentsContract;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Locale;
import java.util.concurrent.TimeUnit;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;
import org.robolectric.shadows.ShadowAlertDialog;
import org.robolectric.shadows.ShadowDialog;
import static org.junit.Assert.*;

@RunWith(RobolectricTestRunner.class)
@Config(sdk=35, qualifiers="mdpi", manifest=Config.NONE)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class ViewerTest {
    private static final String AUTH = "local.terrain.fixture";

    public static class FilesProvider extends ContentProvider {
        private File root;
        private String hiddenFile;
        private boolean noAudio;
        @Override public boolean onCreate() {
            String data = System.getProperty("terrain.data");
            if (data == null || data.isEmpty()) throw new IllegalArgumentException("Supply -PterrainData=<data folder>");
            root = new File(data);
            return true;
        }

        private File file(Uri uri) {
            return new File(root,DocumentsContract.getDocumentId(uri).substring("id:".length()));
        }
        @Override public Cursor query(Uri uri,String[] projection,String sel,String[] args,String order) {
            MatrixCursor c = new MatrixCursor(projection);
            File[] children = file(uri).listFiles();
            if (children == null) throw new IllegalArgumentException("Missing fixture folder: "+file(uri));
            for (File child : children) {
                if (child.getName().equalsIgnoreCase(hiddenFile)) continue;
                if (noAudio && ("sound".equalsIgnoreCase(child.getName()) || "music".equalsIgnoreCase(child.getName())))
                    continue;
                String id = "id:" + root.toPath().relativize(child.toPath()).toString();
                c.addRow(new Object[]{id,child.getName().toUpperCase(Locale.ROOT)});
            }
            return c;
        }
        @Override public ParcelFileDescriptor openFile(Uri uri,String mode) throws FileNotFoundException {
            if (!mode.equals("r")) throw new SecurityException("Read-only fixture");
            return ParcelFileDescriptor.open(file(uri),ParcelFileDescriptor.MODE_READ_ONLY);
        }
        @Override public String getType(Uri uri) { return "application/octet-stream"; }
        @Override public Uri insert(Uri u,ContentValues v) { throw new UnsupportedOperationException(); }
        @Override public int update(Uri u,ContentValues v,String s,String[] a) { throw new UnsupportedOperationException(); }
        @Override public int delete(Uri u,String s,String[] a) { throw new UnsupportedOperationException(); }
    }

    private static Bitmap frame(TerrainView view) {
        Shadows.shadowOf(Looper.getMainLooper()).idle();
        Bitmap pixels = Bitmap.createBitmap(view.getWidth(),view.getHeight(),Bitmap.Config.ARGB_8888);
        view.draw(new Canvas(pixels));
        return pixels;
    }

    private static View find(View root,String label) {
        if (label.equals("Movement pad") && root.getContentDescription()!=null &&
                root.getContentDescription().toString().startsWith(label)) return root;
        if (root instanceof Button && label.contentEquals(((Button)root).getText()) && root.isShown() && root.isEnabled())
            return root;
        if (root instanceof ViewGroup) {
            ViewGroup group=(ViewGroup)root;
            for (int i=0;i<group.getChildCount();i++) {
                View result=find(group.getChildAt(i),label);
                if (result!=null) return result;
            }
        }
        return null;
    }

    private static Button awaitButton(Activity activity,String label) throws InterruptedException {
        long deadline=System.nanoTime()+TimeUnit.SECONDS.toNanos(20);
        do {
            Shadows.shadowOf(Looper.getMainLooper()).idleFor(20,TimeUnit.MILLISECONDS);
            View v=find(activity.getWindow().getDecorView(),label);
            if (v!=null) return (Button)v;
            Thread.sleep(10);
        } while (System.nanoTime()<deadline);
        throw new AssertionError("Did not load "+label);
    }

    private static void layoutDeck(PlayDeck deck,int width,int height) {
        deck.measure(View.MeasureSpec.makeMeasureSpec(width,View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(height,View.MeasureSpec.EXACTLY));
        deck.layout(0,0,width,height);
        View game=deck.getChildAt(0);
        assertTrue("World must fill every pixel of the deck",game.getLeft()==0 && game.getTop()==0 &&
                game.getRight()==width && game.getBottom()==height);
        for (String label:new String[]{"Movement pad","Boost","Jump"}) {
            View key=find(deck,label);
            assertNotNull(label,key);
            assertTrue(label,key.getWidth()>=48 && key.getHeight()>=48 &&
                    key.getLeft()>=0 && key.getTop()>=0 && key.getRight()<=width && key.getBottom()<=height);
            assertTrue("Opaque or missing overlay: "+label,key.getAlpha()>0 && key.getAlpha()<1);
        }
        View pad=find(deck,"Movement pad"), jump=find(deck,"Jump"), boost=find(deck,"Boost");
        assertTrue("Movement area must be reachable with the left thumb",pad.getWidth()>=96 && pad.getRight()<=width/2);
        assertTrue("Jump must stay on the opposite side",jump.getLeft()>=width/2 && jump.getWidth()>=60);
        assertTrue("Boost overlaps Jump",boost.getBottom()<=jump.getTop() || boost.getRight()<=jump.getLeft());
        deck.showControls(false);
        assertEquals(View.INVISIBLE,pad.getVisibility());
        assertEquals(View.INVISIBLE,jump.getVisibility());
        deck.showControls(true);
    }

    private static void select(Dialog dialog,String label) {
        View action=find(dialog.getWindow().getDecorView(),label);
        assertNotNull("Could not find menu item "+label,action);
        action.performClick();
        Shadows.shadowOf(Looper.getMainLooper()).idle();
    }

    private static Dialog pause(Activity activity) {
        activity.dispatchKeyEvent(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_START,KeyEvent.ACTION_DOWN));
        Dialog dialog=ShadowDialog.getLatestDialog();
        assertTrue(dialog.isShowing());
        return dialog;
    }

    @Test public void stickHatAndKeysShareMovementWithoutSticking() {
        PlayInput input=new PlayInput();
        int[] jumps={0};
        Runnable leap=() -> ++jumps[0], menu=() -> fail("Unexpected pause");
        MotionEvent drift=TerrainCheck.stick(-.12f,.06f,0,0);
        MotionEvent diagonal=TerrainCheck.stick(.92f,-.75f,0,0);
        MotionEvent hat=TerrainCheck.stick(.8f,0,-1,0);
        MotionEvent mouse=MotionEvent.obtain(0,1,MotionEvent.ACTION_MOVE,100,100,0);
        try {
            assertFalse(input.motion(mouse));
            assertTrue(input.motion(drift));
            assertEquals(0,input.x());
            assertEquals(0,input.y());
            input.motion(diagonal);
            input.key(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_X,KeyEvent.ACTION_DOWN),true,leap,menu);
            assertTrue("Must be able to boost diagonally",input.x()==1 && input.y()==-1 && input.boost());
            input.motion(hat);
            assertTrue("D-pad takes priority over stick drift",input.x()==-1 && input.y()==0);
            KeyEvent press=TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_A,KeyEvent.ACTION_DOWN);
            input.key(press,false,leap,menu);
            input.key(KeyEvent.changeTimeRepeat(press,10,1),false,leap,menu);
            assertEquals("Holding jump must not spend the double jump",1,jumps[0]);
            input.key(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_A,KeyEvent.ACTION_UP),false,leap,menu);
            input.key(press,false,leap,menu);
            assertEquals(2,jumps[0]);
            input.onInputDeviceRemoved(press.getDeviceId());
            assertTrue("Disconnected gamepad still active",!input.boost() && input.x()==0 && input.y()==0);
            input.key(new KeyEvent(KeyEvent.ACTION_DOWN,KeyEvent.KEYCODE_D),false,leap,menu);
            input.steer(1,0);
            input.steer(0,0);
            assertEquals("Lifting a thumb should not release D",1,input.x());
            input.clear();
            assertEquals(0,input.x());
        } finally {
            drift.recycle(); diagonal.recycle(); hat.recycle(); mouse.recycle();
        }
    }

    @Test public void playPauseAndContinueWithoutAudio() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        FilesProvider provider=Robolectric.buildContentProvider(FilesProvider.class).create(AUTH).get();
        provider.noAudio=true;
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        ctx.getSharedPreferences(TerrainActivity.PREFS,Context.MODE_PRIVATE)
                .edit().putString(TerrainActivity.TREE,tree.toString()).commit();
        try (var app=Robolectric.buildActivity(TerrainActivity.class).setup()) {
            TerrainActivity activity=app.get();
            awaitButton(activity,"PLAY").performClick();
            awaitButton(activity,"SKIP").performClick();
            awaitButton(activity,"TAP TO PLAY").performClick();
            awaitButton(activity,"SKIP").performClick();
            PlayDeck deck=(PlayDeck)awaitButton(activity,"Jump").getParent();
            deck.setPadding(136,0,0,0);
            layoutDeck(deck,2340,1080);
            Bitmap landscape=Bitmap.createBitmap(2340,1080,Bitmap.Config.ARGB_8888);
            try {
                deck.draw(new Canvas(landscape));
                assertEquals("The cutout inset must not clip the world",255,Color.alpha(landscape.getPixel(73,540)));
                assertTrue("Keep the pad clear of the cutout",find(deck,"Movement pad").getLeft()>=136);
            } finally { landscape.recycle(); }
            deck.setPadding(0,0,0,0);
            layoutDeck(deck,320,496);
            PlaySurface game=(PlaySurface)deck.getChildAt(0);
            long down=SystemClock.uptimeMillis();
            TerrainCheck.fingers(deck,down,MotionEvent.ACTION_DOWN,.5f,.5f,false);
            assertTrue(game.input.x()==0 && game.input.y()==0);
            TerrainCheck.fingers(deck,down,MotionEvent.ACTION_MOVE,.88f,.82f,false);
            assertTrue("Diagonal swimming input",game.input.x()==1 && game.input.y()==1);
            TerrainCheck.fingers(deck,down,MotionEvent.ACTION_MOVE,-.2f,.5f,false);
            assertTrue("Must retain direction outside pad bounds",game.input.x()==-1 && game.input.y()==0);
            layoutDeck(deck,732,302);
            assertEquals("Rotation must not leave a direction held",0,game.input.x());
            MotionEvent right=TerrainCheck.stick(.8f,.04f,0,0);
            try { assertTrue(activity.dispatchGenericMotionEvent(right)); }
            finally { right.recycle(); }
            assertEquals(1,game.input.x());
            activity.dispatchKeyEvent(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_START,KeyEvent.ACTION_DOWN));
            Dialog padMenu=ShadowDialog.getLatestDialog();
            assertNotNull(padMenu);
            assertTrue("Start pauses and stops movement",padMenu.isShowing() && game.input.x()==0);
            padMenu.dispatchKeyEvent(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_START,KeyEvent.ACTION_UP));
            padMenu.dispatchKeyEvent(TerrainCheck.button(KeyEvent.KEYCODE_BUTTON_START,KeyEvent.ACTION_DOWN));
            Shadows.shadowOf(Looper.getMainLooper()).idle();
            assertFalse("Start must also resume",padMenu.isShowing());
            for (int action:new int[]{MotionEvent.ACTION_DOWN,MotionEvent.ACTION_UP}) {
                MotionEvent e=MotionEvent.obtain(0,10,action,game.getRight()-24,game.getTop()+40,0);
                try { assertTrue(deck.dispatchTouchEvent(e)); } finally { e.recycle(); }
            }
            Shadows.shadowOf(Looper.getMainLooper()).idleFor(100,TimeUnit.MILLISECONDS);
            Dialog pause=ShadowDialog.getLatestDialog();
            assertNotNull("MENU must accept a touch at the edge of the 48dp hitbox",pause);
            assertTrue(pause.isShowing());
            app.pause().resume();
            assertTrue("Backgrounding must not dismiss the pause menu",pause.isShowing());
            select(pause,"Resume");
            assertFalse(pause.isShowing());
            select(pause(activity),"Levels");
            AlertDialog levels=ShadowAlertDialog.getLatestAlertDialog();
            assertTrue(levels.getButton(DialogInterface.BUTTON_POSITIVE).isEnabled());
            levels.getListView().performItemClick(levels.getListView().getChildAt(1),1,1);
            assertFalse("Unsaved level cannot be continued",levels.getButton(DialogInterface.BUTTON_POSITIVE).isEnabled());
            levels.getButton(DialogInterface.BUTTON_NEUTRAL).performClick();
            Shadows.shadowOf(Looper.getMainLooper()).idle();
            select(pause(activity),"Viewer");
            awaitButton(activity,"Home").performClick();
            awaitButton(activity,"PLAY").performClick();
            select(ShadowDialog.getLatestDialog(),"Continue 1-1");
            awaitButton(activity,"TAP TO PLAY").performClick();
            assertNotNull(awaitButton(activity,"Jump"));
        }
    }

    @Test public void openingAnotherStageRetainsLegacyCheckpoint() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        GameFolder folder=new GameFolder(ctx,tree);
        SharedPreferences prefs=ctx.getSharedPreferences("legacy-save",Context.MODE_PRIVATE);
        PlaySave save=new PlaySave(prefs,tree);
        String key="play:"+tree;
        try (NativeLevel first=folder.load("1-1",true,null)) {
            for (int i=0;i<10;i++) first.advance(12,1,false);
            for (int i=0;i<7;i++) first.advance(12,1,i==0);
            assertEquals(2,first.progress().coins);
            save.write("1-1",first);
            String data=prefs.getString(key+":state:1-1",null);
            prefs.edit().clear().putString(key,"1-1").putString(key+":state",data).commit();
            try (NativeLevel second=folder.load("1-2",true,null)) {
                save.write("1-2",second);
            }
            assertEquals("1-2",save.stage());
            first.restart();
            save.restore("1-1",first);
            assertEquals(2,first.progress().coins);
            assertEquals(20,first.progress().score);
        }
    }

    @Test public void localStoryAndTravel() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        GameFolder folder=new GameFolder(ctx,tree);
        org.junit.Assume.assumeTrue(folder.has("story/scene_0.ini") && folder.stages().size()==50);
        StoryScreen.Reel opening=StoryScreen.opening(folder);
        assertEquals("Opening includes the illustrated scenes, not only text",21,opening.ends.size());
        assertTrue(opening.duration>80000);
        StoryScreen.Reel ending=StoryScreen.ending(folder);
        assertEquals(7,ending.ends.size());
        assertNotNull("Missing victory artwork",ending.victory);
        assertEquals("Each stage supplies its own load tip","tu_vertical_rope",folder.route().stops.get("1-2").hint);
        for (int i=1;i<=5;i++) {
            StoryScreen.Reel gem=StoryScreen.amulet(folder,StoryScreen.amuletChapter(i));
            assertTrue("Missing amulet at the bonus gate for world "+i,gem.amulet && gem.duration>0);
            String stage=i+"-1";
            ScreenArt.Loading loading=new ScreenArt.Loading(folder,stage);
            assertFalse(loading.lines.isEmpty());
            assertNotNull(loading.art.images.get("tip"));
            try (NativeLevel level=folder.load(stage,true,null)) {
                StoryScreen.Reel conversation=StoryScreen.conversation(folder,stage,level);
                assertNotNull("Missing level dialogue "+stage,conversation);
                assertTrue(conversation.ends.size()>=4);
                assertEquals("Dialogue must not advance gameplay",0,level.progress().seconds);
            }
        }
        try (NativeLevel level=folder.load("1-2",true,null)) {
            assertNull(StoryScreen.conversation(folder,"1-2",level));
        }
        PlaySave player=new PlaySave(ctx.getSharedPreferences("map-preview",Context.MODE_PRIVATE),tree);
        ScreenArt map=ScreenArt.map(folder,player);
        assertNotNull(map.images.get("point_enable"));
        MenuScreen.Choices replay=new MenuScreen.Choices(ctx,map,map.labels.get("1-1"),
                new String[]{"Continue","Start level"},i -> {},() -> {});
        replay.layout(0,0,800,600);
        Bitmap image=Bitmap.createBitmap(800,600,Bitmap.Config.ARGB_8888);
        try {
            replay.draw(new Canvas(image));
            assertTrue("Missing map replay panel",Color.alpha(image.getPixel(400,300))>200);
        } finally { image.recycle(); }
    }

    @Test public void clearedCourseFundsOneIslandPerPlayer() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        GameFolder folder=new GameFolder(ctx,tree);
        org.junit.Assume.assumeTrue(folder.has("maps/map1-9.map") && folder.has("shop/land.jpg"));
        SharedPreferences prefs=ctx.getSharedPreferences("island-test",Context.MODE_PRIVATE);
        PlaySave save=new PlaySave(prefs,tree);
        ScreenArt.Upgrade first=ScreenArt.island(folder,save).offers.get("home");
        assertThrows(IOException.class,() -> save.buy(first));
        try (NativeLevel level=folder.load("1-9",true,null);
             java.io.BufferedReader reader=new java.io.BufferedReader(new java.io.InputStreamReader(
                     ViewerTest.class.getResourceAsStream("/courses.txt"),java.nio.charset.StandardCharsets.US_ASCII))) {
            String run=reader.lines().filter(s -> s.startsWith("1-9 ")).findFirst().orElseThrow();
            PairReference.replay(level,folder.loadHud("1-9",level),run.split(" "));
            assertEquals(NativeLevel.COMPLETE,level.progress().outcome);
            int earned=level.progress().score;
            save.write("1-9",level);
            save.buy(first);
            assertThrows(IOException.class,() -> save.buy(first));
            level.restart();
            save.restore("1-9",level);
            save.write("1-9",level);
            PlaySave reloaded=new PlaySave(prefs,tree);
            assertEquals(earned-3000,reloaded.balance());
            assertEquals(reloaded.balance(),reloaded.money("1-9",level.progress()));
            assertEquals(1,reloaded.upgrade("home"));
            ScreenArt shop=ScreenArt.island(folder,reloaded);
            assertNotNull(shop.images.get("home01"));
            assertEquals(9000,shop.offers.get("home").cost);
            assertThrows(IOException.class,() -> reloaded.buy(shop.offers.get("home")));
            assertEquals(earned-3000,reloaded.balance());
            reloaded.buy(shop.offers.get("land"));
            assertEquals(earned-6000,reloaded.balance());
            PlaySave second=new PlaySave(prefs,tree,1);
            assertFalse(second.has("1-9"));
            assertEquals(0,second.balance());
            assertEquals(0,second.upgrade("home"));
        }
    }

    @Test public void mapRewardsAndPurchasesSurviveReplay() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        GameFolder folder=new GameFolder(ctx,tree);
        org.junit.Assume.assumeTrue(folder.stages().size()==50 && folder.has("maps/map.map"));
        SharedPreferences prefs=ctx.getSharedPreferences("travel-test",Context.MODE_PRIVATE);
        GameFolder.Route route=folder.route();
        PlaySave save=new PlaySave(prefs,tree);
        GameFolder.Stop free=route.stops.get("1-7"), paid=route.stops.get("1-8");
        assertFalse(save.reachable(free));
        assertEquals("1-7",route.nextOnMap("1-6",folder.stages()));
        assertEquals("2-1",folder.next("1-6",folder.stages()));
        try (var controls=new java.io.BufferedReader(new java.io.InputStreamReader(
                ViewerTest.class.getResourceAsStream("/courses.txt"),java.nio.charset.StandardCharsets.US_ASCII))) {
            for (String id:new String[]{"1-6","1-7"}) {
                String run=controls.lines().filter(s -> s.startsWith(id+" ")).findFirst().orElseThrow();
                try (NativeLevel level=folder.load(id,true,null)) {
                    PairReference.replay(level,folder.loadHud(id,level),run.split(" "));
                    assertEquals(NativeLevel.COMPLETE,level.progress().outcome);
                    save.write(id,level);
                    if (id.equals("1-6")) {
                        assertTrue(save.reachable(free));
                        assertFalse(save.needsStars(free));
                        assertTrue(save.needsStars(paid));
                        assertThrows(IOException.class,() -> save.unlock(route,paid));
                    } else {
                        int campaign=save.stars("1-6");
                        assertEquals(campaign+30,save.starBalance(route));
                        save.unlock(route,paid);
                        save.write(id,level);
                        PlaySave reloaded=new PlaySave(prefs,tree);
                        assertEquals(campaign,reloaded.starBalance(route));
                        assertFalse(reloaded.needsStars(paid));
                        assertThrows(IOException.class,() -> reloaded.unlock(route,paid));
                        assertTrue(new PlaySave(prefs,tree,1).needsStars(paid));
                    }
                }
            }
        }
    }

    @Test public void timedOutBonusBanksPartialStarsOnceButRestartsAtSpawn() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        GameFolder folder=new GameFolder(ctx,tree);
        org.junit.Assume.assumeTrue(folder.stages().contains("4-10"));
        PlaySave save=new PlaySave(ctx.getSharedPreferences("timeout-test",Context.MODE_PRIVATE),tree);
        try (NativeLevel level=folder.load("4-10",true,null);
             var controls=new java.io.BufferedReader(new java.io.InputStreamReader(
                     ViewerTest.class.getResourceAsStream("/courses.txt"),java.nio.charset.StandardCharsets.US_ASCII))) {
            String run=controls.lines().filter(s -> s.startsWith("4-10 ")).findFirst().orElseThrow();
            PlayHud hud=folder.loadHud("4-10",level);
            // Grab the rope after the second treasure and wait for the 60 s timer (longplay 2:48:58).
            String[] partial=java.util.Arrays.copyOf(run.split(" "),22);
            partial[21]="5000";
            PairReference.replay(level,hud,partial);
            assertTrue(level.progress().timedOut());
            save.write("4-10",level);
            save.write("4-10",level);
            assertEquals(550,save.balance());
            assertEquals(10,save.stars("4-10"));
            save.restore("4-10",level);
            assertEquals(NativeLevel.PLAYING,level.progress().outcome);
            assertEquals(0,level.progress().seconds);
            assertEquals(0,level.progress().treasure);
            PairReference.replay(level,hud,run.split(" "));
            assertEquals(NativeLevel.COMPLETE,level.progress().outcome);
            save.write("4-10",level);
            assertEquals(20,save.stars("4-10"));
            assertEquals(550,save.balance());
        }
    }

    @Test public void bundledDataResolvesMixedCasePathsWithoutStorageAccess() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        File pack=File.createTempFile("pack-", ".apk",ctx.getCacheDir());
        try (ZipOutputStream zip=new ZipOutputStream(new FileOutputStream(pack))) {
            for (String path:new String[]{"Maps/Map1-1.MAP","Maps/Map1-1.wrf","Maps/Map1-2.map","Art/_Mask.TGA"}) {
                zip.putNextEntry(new ZipEntry("assets/data/"+path));
                zip.write(new byte[]{4,8,15});
                zip.closeEntry();
            }
        }
        assertNotEquals(0,ctx.getAssets().addAssetPath(pack.getAbsolutePath()));
        assertTrue(GameFolder.hasBundle(ctx.getAssets()));
        GameFolder folder=new GameFolder(ctx,GameFolder.BUNDLED);
        assertTrue("Cannot resolve mixed case in "+java.util.Arrays.toString(ctx.getAssets().list("data")),
                folder.has("maps/map1-1.map"));
        assertEquals(java.util.Collections.singletonList("1-1"),folder.stages());
        assertArrayEquals(new byte[]{4,8,15},folder.read("art/_mask.tga",false));
        assertNull(folder.read("maps/map.map",true));
        assertThrows(IOException.class,() -> folder.read("maps/map1-2.wrf",false));
    }

    @Test public void noBundledDataStillOffersFolderPicker() throws Exception {
        try (var app=Robolectric.buildActivity(TerrainActivity.class).setup()) {
            assertNotNull(awaitButton(app.get(),"Choose data folder"));
        }
    }

    @Test public void partialFolderOpensViewerWithoutFrontEndAssets() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        FilesProvider provider=Robolectric.buildContentProvider(FilesProvider.class).create(AUTH).get();
        provider.hiddenFile="sky_back.jpg";
        Uri tree=DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        ctx.getSharedPreferences(TerrainActivity.PREFS,Context.MODE_PRIVATE)
                .edit().putString(TerrainActivity.TREE,tree.toString()).commit();
        try (var app=Robolectric.buildActivity(TerrainActivity.class).setup()) {
            TerrainActivity activity=app.get();
            assertNotNull(awaitButton(activity,"Tile pair"));
            assertNotNull(awaitButton(activity,"Play level 1"));
        }
    }

    @Test public void missingDecorationSharedWithBackgroundIsRequired() {
        Context ctx=RuntimeEnvironment.getApplication();
        FilesProvider provider=Robolectric.buildContentProvider(FilesProvider.class).create(AUTH).get();
        provider.hiddenFile="palm2.jpg";
        GameFolder folder=new GameFolder(ctx,DocumentsContract.buildTreeDocumentUri(AUTH,"id:"));
        IOException error=assertThrows(IOException.class,() -> {
            try (NativeLevel ignored=folder.load("1-1",true,null)) { fail("Loaded without a required palm"); }
        });
        assertTrue(error.getMessage(),error.getMessage().contains("missing required sprite: design1/decor/palm2"));
    }

    @Test public void openAndDrawLocalCourses() throws Exception {
        Context ctx=RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        GameFolder folder=new GameFolder(ctx,DocumentsContract.buildTreeDocumentUri(AUTH,"id:"));
        java.util.List<String> levels=folder.stages();
        assertTrue(levels.contains("1-1") && levels.contains("1-2"));
        int challenges=0;
        for (String id:levels) {
            try (NativeLevel level=folder.load(id,true,null)) {
                PlayHud hud=folder.loadHud(id,level);
                level.advance(10,0,0,false,false);
                NativeLevel.Progress p=level.progress();
                if (p.required>0) {
                    assertTrue(id,p.limit>0);
                    ++challenges;
                }
                int w=412,h=540;
                int[] origin=level.cameraView(w,h);
                Bitmap frame=Bitmap.createBitmap(w,h,Bitmap.Config.ARGB_8888);
                try {
                    frame.setPixels(level.render(origin[0],origin[1],w,h),0,w,0,0,w,h);
                    hud.draw(new Canvas(frame),w,h,p);
                    assertTrue("No terrain at "+id,Color.alpha(frame.getPixel(w/2,h/2))>0);
                } finally { frame.recycle(); }
            } catch (IOException e) {
                throw new IOException("Loading "+id+": "+e.getMessage(),e);
            }
        }
        System.out.println("Rendered "+levels.size()+" installed stages, including "+challenges+" collection challenges.");
    }

    @Test public void readLocalAssetsRenderReferencePairAndDrag() throws Exception {
        Context ctx = RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree = DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        try (NativeLevel level = new GameFolder(ctx,tree).load()) {
            int[] pixels = PairReference.check(level);
            Bitmap display = Bitmap.createBitmap(pixels,128,48,Bitmap.Config.ARGB_8888);
            display.getPixels(pixels,0,128,0,0,128,48);
            PairReference.checkAlpha(pixels);

            Activity a = Robolectric.buildActivity(Activity.class).setup().get();
            TerrainView v = new TerrainView(a,level,level.bounds(),Runnable::run,
                    message -> { throw new AssertionError(message); },-1344,-24);
            a.setContentView(v,new ViewGroup.LayoutParams(320,240));
            v.layout(0,0,320,240);
            Bitmap before = frame(v);
            int sample = before.getPixel(v.getWidth()/2+32,v.getHeight()/2);
            // Right tile center after compositing the Android bitmap over the view's dark background.
            assertTrue("visible right tile", Math.abs(Color.red(sample)-204)<=4 &&
                    Math.abs(Color.green(sample)-178)<=4 && Math.abs(Color.blue(sample)-201)<=4);
            float startX = v.centerX();
            for (int action : new int[]{MotionEvent.ACTION_DOWN,MotionEvent.ACTION_MOVE,MotionEvent.ACTION_UP}) {
                MotionEvent event = MotionEvent.obtain(0,10,action,action==MotionEvent.ACTION_DOWN ? 20 : 190,40,0);
                try { v.dispatchTouchEvent(event); } finally { event.recycle(); }
            }
            assertTrue("drag changes camera",v.centerX()<startX);
            assertFalse("drag changes displayed pixels",before.sameAs(frame(v)));
            v.focusPair();
            assertEquals(startX,v.centerX(),0.001f);
            assertTrue("recenter restores displayed pixels",before.sameAs(frame(v)));
            v.stop();
        }
        GameFolder playFolder=new GameFolder(ctx,tree);
        PlaySave save=new PlaySave(ctx.getSharedPreferences("replay-test",Context.MODE_PRIVATE),tree);
        NativeLevel.Progress cleared=PairReference.checkStages(playFolder,save);
        if (playFolder.stages().size()==50) {
            System.out.println(PairReference.checkRemaining(playFolder,save,cleared,
                    ViewerTest.class.getResourceAsStream("/courses.txt")));
        }
        Uri wrong = DocumentsContract.buildTreeDocumentUri(AUTH,"id:design1");
        IOException missing = assertThrows(IOException.class,() -> new GameFolder(ctx,wrong).load());
        assertTrue(missing.getMessage().contains("maps/map1-1.map"));
        System.out.println("API 35 host simulation: document tree -> Android JPEG decode -> JNI -> bitmap; " +
                "6,144/6,144 alpha values, both tiles, drag, recenter and wrong-folder checks passed.");
    }
}
