package org.alexgordon.terrain;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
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
    private Button focus, alex;
    private Button mode;
    private LinearLayout controls;
    private Uri folder;
    private TerrainView terrain;
    private PlaySurface game;
    private boolean resumed;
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
        alex = new Button(this);
        alex.setText("Alex");
        alex.setEnabled(false);
        bar.addView(alex);
        root.addView(bar);
        status = new TextView(this);
        status.setPadding(16, 4, 16, 8);
        status.setText("Copy the game's data folder to your phone, then choose it above.");
        root.addView(status);
        display = new FrameLayout(this);
        root.addView(display, new LinearLayout.LayoutParams(-1, 0, 1));
        LinearLayout gameBar = new LinearLayout(this);
        mode = new Button(this);
        mode.setText("Play level 1");
        mode.setEnabled(false);
        mode.setOnClickListener(v -> load(folder,null,game==null));
        gameBar.addView(mode);
        controls = new LinearLayout(this);
        controls.setMotionEventSplittingEnabled(true);
        controls.setVisibility(View.GONE);
        addArrow("Left",false);
        addArrow("Right",true);
        Button leap = new Button(this);
        leap.setText("Jump");
        leap.setOnClickListener(v -> { if (game!=null) game.jump(); });
        controls.addView(leap,new LinearLayout.LayoutParams(0,-2,1));
        gameBar.addView(controls,new LinearLayout.LayoutParams(0,-2,1));
        root.addView(gameBar);
        setContentView(root);
        String saved = getSharedPreferences(PREFS, MODE_PRIVATE).getString(TREE, null);
        if (saved != null) load(Uri.parse(saved), state, false);
    }

    @Override public void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        load(data.getData(),null,false);
    }

    private void addArrow(String label, boolean right) {
        Button button=new Button(this);
        button.setText(label);
        button.setOnTouchListener((v,e) -> {
            if (game==null) return false;
            int action=e.getActionMasked();
            if (action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) {
                boolean held=action==MotionEvent.ACTION_DOWN;
                if (right) game.holdRight(held); else game.holdLeft(held);
                button.setPressed(held);
                if (action==MotionEvent.ACTION_UP) v.performClick();
            }
            return true;
        });
        controls.addView(button,new LinearLayout.LayoutParams(0,-2,1));
    }

    private void releaseLevel() {
        if (game != null) { game.close(); display.removeView(game); game=null; }
        if (terrain != null) { terrain.stop(); display.removeView(terrain); terrain = null; }
        if (level != null) { NativeLevel old = level; worker.execute(old::close); level = null; }
        focus.setEnabled(false);
        alex.setEnabled(false);
    }

    private void load(Uri uri, Bundle savedCamera, boolean play) {
        int ticket = ++generation;
        mode.setEnabled(false);
        if (game!=null) game.pauseGame();
        status.setText(play ? "Loading level 1 gameplay assets..." : "Reading level 1 and its textures...");
        worker.execute(() -> {
            try {
                GameFolder source = new GameFolder(getContentResolver(),uri);
                PlayHud hud=play ? source.loadHud() : null;
                NativeLevel opened = source.load(play);
                int[] bounds;
                float[] player;
                try { bounds = opened.bounds(); player = opened.playerAnchor(); }
                catch (IOException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket != generation) { opened.close(); return; }
                    try {
                        getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    } catch (SecurityException e) {
                        opened.close();
                        mode.setEnabled(folder!=null);
                        if (game!=null && resumed) game.resumeGame();
                        status.setText("Could not keep read access. Choose a local data folder.");
                        return;
                    }
                    releaseLevel();
                    level = opened;
                    folder=uri;
                    SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
                    String previous = prefs.getString(TREE, null);
                    prefs.edit().putString(TREE, uri.toString()).apply();
                    if (previous != null && !previous.equals(uri.toString())) releaseGrant(Uri.parse(previous));
                    boolean hasPlayer = player.length == 2;
                    float startX = hasPlayer ? player[0] : -1344;
                    float startY = hasPlayer ? player[1] : -24;
                    mode.setEnabled(true);
                    mode.setText(play ? "Viewer" : "Play level 1");
                    controls.setVisibility(play ? View.VISIBLE : View.GONE);
                    alex.setText(play ? "Respawn" : "Alex");
                    if (play) {
                        game = new PlaySurface(this,opened,hud,worker,status::setText,
                                p -> status.setText(p.outcome==NativeLevel.COMPLETE ? "Level 1 complete! Tap the game to play again." :
                                        p.outcome==NativeLevel.GAME_OVER ? "Game over. Tap the game to try again." :
                                        "Level 1  |  Coins: "+p.coins+"/"+p.totalCoins+
                                        (p.checkpoint==0 ? "" : "  |  Checkpoint "+p.checkpoint)));
                        display.addView(game);
                        alex.setEnabled(true);
                        alex.setOnClickListener(v -> game.requestRespawn());
                        status.setText("Level 1");
                        if (resumed) game.resumeGame();
                        return;
                    }
                    terrain = new TerrainView(this, opened, bounds, worker, status::setText,
                            savedCamera == null ? startX : savedCamera.getFloat("x", startX),
                            savedCamera == null ? startY : savedCamera.getFloat("y", startY));
                    display.addView(terrain);
                    focus.setEnabled(true);
                    alex.setEnabled(hasPlayer);
                    alex.setOnClickListener(v -> terrain.focusAt(startX,startY));
                    status.setText(hasPlayer ? "Level 1: Alex at the start  |  Drag to pan"
                            : "Terrain only: copy map1-1.wrf and the hero assets to show Alex.");
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> {
                    if (ticket != generation) return;
                    mode.setEnabled(folder!=null);
                    if (game!=null && resumed) game.resumeGame();
                    status.setText("Cannot load level 1: " + e.getMessage());
                });
            }

        });
    }

    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        if (game!=null) game.resumeGame();
    }

    @Override protected void onPause() {
        resumed=false;
        if (game!=null) game.pauseGame();
        super.onPause();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (game!=null && (e.getAction()==KeyEvent.ACTION_DOWN || e.getAction()==KeyEvent.ACTION_UP)) {
            boolean down=e.getAction()==KeyEvent.ACTION_DOWN;
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_DPAD_LEFT: case KeyEvent.KEYCODE_A: game.holdLeft(down); return true;
                case KeyEvent.KEYCODE_DPAD_RIGHT: case KeyEvent.KEYCODE_D: game.holdRight(down); return true;
                case KeyEvent.KEYCODE_DPAD_UP: case KeyEvent.KEYCODE_SPACE:
                    if (down && e.getRepeatCount()==0) game.jump(); return true;
                default: break;
            }
        }
        return super.dispatchKeyEvent(e);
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
