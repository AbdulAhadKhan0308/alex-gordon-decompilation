package org.alexgordon.terrain;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.IOException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class TerrainActivity extends Activity {
    private static final int PICK = 1;
    static final String PREFS = "terrain", TREE = "data-tree";
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private TextView status;
    private FrameLayout display;
    private Button focus;
    private TerrainView terrain;
    private NativeLevel level;
    private int generation;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setFitsSystemWindows(true);
        LinearLayout bar = new LinearLayout(this);
        Button choose = new Button(this);
        choose.setText("Choose data folder");
        choose.setOnClickListener(v -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            startActivityForResult(intent, PICK);
        });
        bar.addView(choose);
        focus = new Button(this);
        focus.setText("Tile pair");
        focus.setEnabled(false);
        focus.setOnClickListener(v -> terrain.focusPair());
        bar.addView(focus);
        root.addView(bar);
        status = new TextView(this);
        status.setPadding(16, 4, 16, 8);
        status.setText("Copy the game's data folder to your phone, then choose it above.");
        root.addView(status);
        display = new FrameLayout(this);
        root.addView(display, new LinearLayout.LayoutParams(-1, 0, 1));
        setContentView(root);
        String saved = getSharedPreferences(PREFS, MODE_PRIVATE).getString(TREE, null);
        if (saved != null) load(Uri.parse(saved), state == null ? -1344 : state.getFloat("x",-1344),
                state == null ? -24 : state.getFloat("y",-24));
    }

    @Override public void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        load(data.getData(),-1344,-24);
    }

    private void releaseLevel() {
        if (terrain != null) { terrain.stop(); display.removeView(terrain); terrain = null; }
        if (level != null) { NativeLevel old = level; worker.execute(old::close); level = null; }
        focus.setEnabled(false);
    }

    private void load(Uri uri, float x, float y) {
        int ticket = ++generation;
        releaseLevel();
        status.setText("Reading level 1 and its textures...");
        worker.execute(() -> {
            try {
                NativeLevel opened = new GameFolder(getContentResolver(), uri).load();
                int[] bounds;
                try { bounds = opened.bounds(); }
                catch (IOException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket != generation) { opened.close(); return; }
                    try {
                        getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    } catch (SecurityException e) {
                        opened.close();
                        status.setText("Could not keep read access. Choose a local data folder.");
                        return;
                    }
                    level = opened;
                    SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
                    String previous = prefs.getString(TREE, null);
                    prefs.edit().putString(TREE, uri.toString()).apply();
                    if (previous != null && !previous.equals(uri.toString())) releaseGrant(Uri.parse(previous));
                    terrain = new TerrainView(this, opened, bounds, worker, status::setText, x, y);
                    display.addView(terrain);
                    focus.setEnabled(true);
                    status.setText("Level 1 terrain  |  Drag to pan");
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> {
                    if (ticket != generation) return;
                    status.setText("Cannot load level 1: " + e.getMessage());
                });
            }
        });
    }

    private void releaseGrant(Uri uri) {
        for (android.content.UriPermission p : getContentResolver().getPersistedUriPermissions())
            if (p.isReadPermission() && uri.equals(p.getUri())) {
                getContentResolver().releasePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                return;
            }
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        if (terrain != null) { state.putFloat("x",terrain.centerX()); state.putFloat("y",terrain.centerY()); }
    }

    @Override protected void onDestroy() {
        ++generation;
        releaseLevel();
        worker.shutdown();
        super.onDestroy();
    }
}
