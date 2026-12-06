package org.alexgordon.terrain;

import android.app.Activity;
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
import android.provider.DocumentsContract;
import android.view.MotionEvent;
import android.view.ViewGroup;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.Locale;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;
import static org.junit.Assert.*;

@RunWith(RobolectricTestRunner.class)
@Config(sdk=35, qualifiers="mdpi", manifest=Config.NONE)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class ViewerTest {
    private static final String AUTH = "local.terrain.fixture";

    public static class FilesProvider extends ContentProvider {
        private File root;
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

    @Test public void readLocalAssetsRenderReferencePairAndDrag() throws Exception {
        Context ctx = RuntimeEnvironment.getApplication();
        Robolectric.buildContentProvider(FilesProvider.class).create(AUTH);
        Uri tree = DocumentsContract.buildTreeDocumentUri(AUTH,"id:");
        try (NativeLevel level = new GameFolder(ctx.getContentResolver(),tree).load()) {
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
        GameFolder playFolder=new GameFolder(ctx.getContentResolver(),tree);
        try (NativeLevel playable = playFolder.load(true)) {
            PairReference.checkPlay(playable,playFolder.loadHud());
        }
        Uri wrong = DocumentsContract.buildTreeDocumentUri(AUTH,"id:design1");
        IOException missing = assertThrows(IOException.class,() -> new GameFolder(ctx.getContentResolver(),wrong).load());
        assertTrue(missing.getMessage().contains("maps/map1-1.map"));
        System.out.println("API 35 host simulation: document tree -> Android JPEG decode -> JNI -> bitmap; " +
                "6,144/6,144 alpha values, both tiles, drag, recenter and wrong-folder checks passed.");
    }
}
