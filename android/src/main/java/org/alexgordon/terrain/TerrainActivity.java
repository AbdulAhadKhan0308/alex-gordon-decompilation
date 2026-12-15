package org.alexgordon.terrain;

import android.app.Activity;
import android.app.AlertDialog;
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
import java.util.Collections;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.BiConsumer;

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
    private AlertDialog gameDialog;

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
        mode.setOnClickListener(v -> {
            if (game!=null) {
                game.saveNow();
                load(folder,null,null,null);
                return;
            }
            String savedStage=saveFor(folder).stage();
            if (savedStage==null) load(folder,null,GameFolder.FIRST,null);
            else new AlertDialog.Builder(this).setTitle("Saved game")
                    .setPositiveButton("Continue "+savedStage,(dialog,i) -> load(folder,null,savedStage,null,true))
                    .setNegativeButton("New game",(dialog,i) -> load(folder,null,GameFolder.FIRST,null))
                    .show();
        });
        gameBar.addView(mode);
        controls = new LinearLayout(this);
        controls.setMotionEventSplittingEnabled(true);
        controls.setVisibility(View.GONE);
        addHold("Left",PlaySurface::holdLeft);
        addHold("Right",PlaySurface::holdRight);
        addHold("Up",PlaySurface::holdUp);
        addHold("Down",PlaySurface::holdDown);
        addHold("Boost",PlaySurface::holdBoost);
        Button leap=control("Jump");
        leap.setOnClickListener(v -> { if (game!=null) game.jump(); });
        gameBar.addView(controls,new LinearLayout.LayoutParams(0,-2,1));
        root.addView(gameBar);
        setContentView(root);
        String saved = getSharedPreferences(PREFS, MODE_PRIVATE).getString(TREE, null);
        if (saved != null) load(Uri.parse(saved),state,null,null);
    }

    @Override public void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        load(data.getData(),null,null,null);
    }

    private Button control(String label) {
        Button button=new Button(this);
        button.setText(label);
        button.setPadding(0,0,0,0);
        button.setAllCaps(false);
        button.setTextSize(12);
        controls.addView(button,new LinearLayout.LayoutParams(0,-2,1));
        return button;
    }

    private void addHold(String label,BiConsumer<PlaySurface,Boolean> control) {
        Button button=control(label);
        button.setOnTouchListener((v,e) -> {
            if (game==null) return false;
            int action=e.getActionMasked();
            if (action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_UP || action==MotionEvent.ACTION_CANCEL) {
                boolean held=action==MotionEvent.ACTION_DOWN;
                control.accept(game,held);
                button.setPressed(held);
                if (action==MotionEvent.ACTION_UP) v.performClick();
            }
            return true;
        });
    }

    private void releaseLevel() {
        if (gameDialog!=null) gameDialog.dismiss();
        if (game != null) { game.close(); display.removeView(game); game=null; }
        if (terrain != null) { terrain.stop(); display.removeView(terrain); terrain = null; }
        if (level != null) { NativeLevel old = level; worker.execute(old::close); level = null; }
        focus.setEnabled(false);
        alex.setEnabled(false);
    }

    private void showPaused(AlertDialog.Builder builder) {
        if (game==null || !mode.isEnabled() || gameDialog!=null) return;
        game.pauseGame();
        gameDialog=builder.create();
        gameDialog.setOnDismissListener(dialog -> {
            gameDialog=null;
            if (resumed && game!=null && mode.isEnabled()) game.resumeGame();
        });
        gameDialog.show();
    }

    private void pauseMenu() {
        if (game==null || !mode.isEnabled()) return;
        game.saveNow();
        AlertDialog.Builder pause=new AlertDialog.Builder(this).setTitle("Paused");
        if (game.hasAudio()) {
            SharedPreferences prefs=getSharedPreferences(PREFS,MODE_PRIVATE);
            String[] keys={PlayAudio.MUSIC,PlayAudio.EFFECTS};
            pause.setMultiChoiceItems(new String[]{"Music","Sound effects"},
                    new boolean[]{prefs.getBoolean(keys[0],true),prefs.getBoolean(keys[1],true)},
                    (dialog,i,checked) -> prefs.edit().putBoolean(keys[i],checked).apply());
        }
        showPaused(pause
                .setPositiveButton("Resume",null)
                .setNegativeButton("Replay",(dialog,which) -> game.replay())
                .setNeutralButton("Viewer",(dialog,which) -> load(folder,null,null,null)));
    }

    private void chooseLevel(List<String> levels) {
        showPaused(new AlertDialog.Builder(this).setTitle("Play a local level")
                .setItems(levels.toArray(new String[0]),(dialog,i) -> load(folder,null,levels.get(i),null)));
    }

    private void complete(String stage,String next,NativeLevel.Progress progress) {
        if (game==null || !mode.isEnabled()) return;
        AlertDialog.Builder result=new AlertDialog.Builder(this).setTitle("Level "+stage+" complete!")
                .setMessage("Money: "+progress.score+"\nCoins: "+progress.coins+" / "+progress.totalCoins+
                        "\nStars: "+progress.starCount()+" / "+Integer.bitCount(progress.starSlots)+
                        "\nSecrets: "+progress.secrets+" / "+progress.totalSecrets+
                        "\nTime: "+progress.seconds+" s")
                .setNegativeButton("Replay",(dialog,which) -> game.replay())
                .setNeutralButton("Viewer",(dialog,which) -> load(folder,null,null,null));
        if (next!=null) result.setPositiveButton("Next: "+next,(dialog,which) -> load(folder,null,next,progress));
        showPaused(result);
    }

    private PlaySave saveFor(Uri uri) { return new PlaySave(getSharedPreferences(PREFS,MODE_PRIVATE),uri); }

    private void load(Uri uri, Bundle savedCamera, String stage, NativeLevel.Progress previousLevel) {
        load(uri,savedCamera,stage,previousLevel,false);
    }

    private void load(Uri uri, Bundle savedCamera, String stage, NativeLevel.Progress previousLevel,boolean restore) {
        boolean play=stage!=null;
        PlaySave save=saveFor(uri);
        int ticket = ++generation;
        mode.setEnabled(false);
        if (game!=null) game.pauseGame();
        status.setText(play ? "Loading level "+stage+"..." : "Reading level 1 and its textures...");
        worker.execute(() -> {
            try {
                GameFolder source = new GameFolder(getContentResolver(),uri);
                List<String> stages=play ? source.stages() : Collections.emptyList();
                String next=play ? source.next(stage,stages) : null;
                NativeLevel opened=play ? source.load(stage,true,previousLevel) : source.load();
                int[] bounds;
                float[] player;
                PlayHud hud;
                PlayAudio audio;
                try {
                    if (restore) save.restore(stage,opened);
                    hud=play ? source.loadHud(stage,opened) : null;
                    bounds=opened.bounds();
                    player=opened.playerAnchor();
                    audio=play ? new PlayAudio(getApplicationContext(),source,
                            source.musicTrack(stage,opened.progress().limit>0)) : null;
                }
                catch (IOException | SecurityException | IllegalArgumentException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket != generation) {
                        if (audio!=null) audio.close();
                        opened.close();
                        return;
                    }
                    try {
                        getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    } catch (SecurityException e) {
                        if (audio!=null) audio.close();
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
                    mode.setText(play ? "Viewer" : save.stage()!=null ? "Play" : "Play level 1");
                    controls.setVisibility(play ? View.VISIBLE : View.GONE);
                    alex.setText(play ? "Respawn" : "Alex");
                    focus.setText(play ? "Levels" : "Tile pair");
                    focus.setEnabled(true);
                    if (play) {
                        focus.setOnClickListener(v -> chooseLevel(stages));
                        game = new PlaySurface(this,opened,hud,audio,stage,save,worker,status::setText,
                                p -> status.setText(p.outcome==NativeLevel.COMPLETE ? "Level "+stage+" complete! Tap to continue." :
                                        p.outcome==NativeLevel.GAME_OVER ? "Game over. Tap the game to try again." :
                                        p.outcome==NativeLevel.FAILED ? "Challenge failed. Tap to retry." :
                                        "Level "+stage+(p.required>0 ? "  |  Treasure: "+p.treasure+"/"+p.required+
                                                (p.totalSecrets>0 ? "  |  Secrets: "+p.secrets+"/"+p.totalSecrets : "") :
                                                "  |  Coins: "+p.coins+"/"+p.totalCoins)+
                                        (p.swimming() ? "  |  Oxygen: "+p.airPermille/10+"%" :
                                         p.checkpoint==0 ? "" : "  |  Checkpoint "+p.checkpoint)),
                                p -> complete(stage,next,p),this::pauseMenu);
                        display.addView(game);
                        alex.setEnabled(true);
                        alex.setOnClickListener(v -> game.requestRespawn());
                        status.setText("Level "+stage);
                        if (resumed) game.resumeGame();
                        return;
                    }
                    terrain = new TerrainView(this, opened, bounds, worker, status::setText,
                            savedCamera == null ? startX : savedCamera.getFloat("x", startX),
                            savedCamera == null ? startY : savedCamera.getFloat("y", startY));
                    display.addView(terrain);
                    focus.setOnClickListener(v -> terrain.focusPair());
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
                    status.setText("Cannot load level "+(play ? stage : GameFolder.FIRST)+": " + e.getMessage());
                });
            }

        });
    }

    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        if (game!=null && gameDialog==null && mode.isEnabled()) game.resumeGame();
    }

    @Override protected void onPause() {
        resumed=false;
        if (game!=null) {
            game.pauseGame();
            game.saveNow();
        }
        super.onPause();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (game!=null && (e.getAction()==KeyEvent.ACTION_DOWN || e.getAction()==KeyEvent.ACTION_UP)) {
            boolean down=e.getAction()==KeyEvent.ACTION_DOWN;
            switch (e.getKeyCode()) {
                case KeyEvent.KEYCODE_DPAD_LEFT: case KeyEvent.KEYCODE_A: game.holdLeft(down); return true;
                case KeyEvent.KEYCODE_DPAD_RIGHT: case KeyEvent.KEYCODE_D: game.holdRight(down); return true;
                case KeyEvent.KEYCODE_DPAD_UP:
                    if (down && e.getRepeatCount()==0 && !game.steeringVertically()) game.jump();
                    game.holdUp(down); return true;
                case KeyEvent.KEYCODE_W: game.holdUp(down); return true;
                case KeyEvent.KEYCODE_DPAD_DOWN: case KeyEvent.KEYCODE_S: game.holdDown(down); return true;
                case KeyEvent.KEYCODE_CTRL_LEFT: case KeyEvent.KEYCODE_CTRL_RIGHT: game.holdBoost(down); return true;
                case KeyEvent.KEYCODE_SPACE:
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
