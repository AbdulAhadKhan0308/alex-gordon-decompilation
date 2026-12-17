package org.alexgordon.terrain;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.text.InputFilter;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class TerrainActivity extends Activity {
    private static final int PICK=1;
    static final String PREFS="terrain", TREE="data-tree";
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private SharedPreferences prefs;
    private FrameLayout display;
    private Uri folder;
    private GameFolder source;
    private List<String> stages=Collections.emptyList();
    private GameFolder.Route route;
    private boolean themed,resumed;
    private String playerKey;
    private PlaySave save;
    private TerrainView terrain;
    private PlaySurface game;
    private NativeLevel level;
    private PlayAudio pendingAudio,menuAudio;
    private StoryScreen story;
    private int generation;
    private AlertDialog gameDialog;
    private Runnable ready;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        prefs=getSharedPreferences(PREFS,MODE_PRIVATE);
        if (Build.VERSION.SDK_INT>=28) {
            WindowManager.LayoutParams params=getWindow().getAttributes();
            params.layoutInDisplayCutoutMode=Build.VERSION.SDK_INT>=30 ?
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS :
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(params);
        }
        display=new FrameLayout(this);
        display.setBackgroundColor(0xff112d41);
        setContentView(display);
        immersive();
        if (Build.VERSION.SDK_INT>=33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,this::back);
        String saved=prefs.getString(TREE,null);
        if (saved==null) setup("Choose the game's data folder to get started.");
        else connect(Uri.parse(saved),state);
    }

    private void immersive() {
        if (Build.VERSION.SDK_INT>=30) {
            getWindow().setDecorFitsSystemWindows(false);
            WindowInsetsController controller=getWindow().getInsetsController();
            if (controller!=null) {
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
                    View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) immersive();
    }

    private void show(View view) {
        if (story!=null) story.running(false);
        story=view instanceof StoryScreen ? (StoryScreen)view : null;
        display.removeAllViews();
        view.setOnApplyWindowInsetsListener((v,insets) -> {
            if (Build.VERSION.SDK_INT>=28) {
                DisplayCutout cutout=insets.getDisplayCutout();
                if (cutout==null) v.setPadding(0,0,0,0);
                else v.setPadding(cutout.getSafeInsetLeft(),cutout.getSafeInsetTop(),
                        cutout.getSafeInsetRight(),cutout.getSafeInsetBottom());
            }
            return insets;
        });
        display.addView(view);
        view.requestApplyInsets();
        if (story!=null && resumed) story.running(true);
    }

    private void message(String text) { Toast.makeText(this,text,Toast.LENGTH_LONG).show(); }

    private TextView text(String label,int size) {
        TextView view=new TextView(this);
        view.setText(label);
        view.setTextSize(size);
        view.setGravity(Gravity.CENTER);
        view.setTextColor(Color.WHITE);
        return view;
    }

    private Button button(String label,Runnable action) {
        Button b=new Button(this);
        b.setText(label);
        b.setOnClickListener(v -> action.run());
        return b;
    }

    private void setup(String reason) {
        LinearLayout panel=new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER);
        panel.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xff13365d,0xff167b96,0xff083c50}));
        panel.addView(text("Alex Gordon Terrain",30));
        panel.addView(text(reason,16));
        panel.addView(button("Choose data folder",this::pick));
        show(panel);
    }

    private void pick() {
        Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent,PICK);
    }

    @Override public void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if (request==PICK && result==RESULT_OK && data!=null && data.getData()!=null) connect(data.getData(),null);
    }

    private void connect(Uri uri,Bundle state) {
        releaseLevel();
        stopMenuAudio();
        int ticket=++generation;
        show(text("Opening game data...",18));
        worker.execute(() -> {
            try {
                GameFolder data=new GameFolder(getContentResolver(),uri);
                if (!data.has("maps/map1-1.map")) throw new IOException("Select data, not the maps folder.");
                List<String> available=data.stages();
                GameFolder.Route world=data.route();
                boolean full=!available.isEmpty() && data.has("images/menu/sky_back.jpg") && data.has("images/buttons/knopka.jpg");
                runOnUiThread(() -> {
                    if (ticket!=generation) return;
                    try {
                        getContentResolver().takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    } catch (SecurityException e) {
                        setup("Could not keep read access. Choose a local data folder.");
                        return;
                    }
                    String previous=prefs.getString(TREE,null);
                    prefs.edit().putString(TREE,uri.toString()).apply();
                    if (previous!=null && !previous.equals(uri.toString())) releaseGrant(Uri.parse(previous));
                    folder=uri; source=data; stages=available; route=world; themed=full;
                    playerKey="player:"+uri;
                    save=new PlaySave(prefs,uri,prefs.getInt(playerKey,0));
                    if (full && (state==null || !state.getBoolean("viewer"))) home();
                    else viewer(state);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> { if (ticket==generation) setup("Cannot open folder: "+e.getMessage()); });
            }
        });
    }

    private void releaseLevel() {
        ready=null;
        if (gameDialog!=null) {
            gameDialog.setOnDismissListener(null);
            gameDialog.dismiss();
            gameDialog=null;
        }
        if (game!=null) { game.close(); game=null; }
        if (terrain!=null) { terrain.stop(); terrain=null; }
        if (pendingAudio!=null) { pendingAudio.close(); pendingAudio=null; }
        if (level!=null) { NativeLevel old=level; level=null; worker.execute(old::close); }
    }

    private void stopMenuAudio() {
        if (menuAudio!=null) { menuAudio.close(); menuAudio=null; }
    }

    private void home() {
        if (!themed) { viewer(null); return; }
        releaseLevel();
        int ticket=++generation;
        show(text("Loading menu...",18));
        GameFolder data=source;
        boolean needMusic=menuAudio==null;
        worker.execute(() -> {
            try {
                ScreenArt art=ScreenArt.home(data);
                PlayAudio music=needMusic ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (ticket!=generation) { if (music!=null) music.close(); return; }
                    if (music!=null) menuAudio=music;
                    if (resumed && menuAudio!=null) menuAudio.resume();
                    show(new MenuScreen.Home(this,art,save.name(),this::selectHome));
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> {
                    if (ticket!=generation) return;
                    message("Cannot load menu: "+e.getMessage());
                    themed=false;
                    viewer(null);
                });
            }
        });
    }

    private void selectHome(String id) {
        switch (id) {
            case "btnStart": play(); break;
            case "btnOptions": options(); break;
            case "btnScore": highScores(); break;
            case "btnWelcome": players(); break;
            case "btnShop": island(save.stage(),null); break;
            case "btnExit": confirmQuit(); break;
            default: throw new IllegalArgumentException("Unknown home action: "+id);
        }
    }

    private void confirmQuit() {
        new AlertDialog.Builder(this).setTitle("Quit game?").setNegativeButton("Cancel",null)
                .setPositiveButton("Quit",(d,i) -> finish()).show();
    }

    private void players() {
        int count=prefs.getInt(playerKey+":count",1);
        String[] names=new String[count+1];
        for (int i=0;i<count;i++) names[i]=new PlaySave(prefs,folder,i).name();
        names[count]="New player";
        new AlertDialog.Builder(this).setTitle("Choose a player").setItems(names,(d,index) -> {
            if (index<count) { switchPlayer(index); return; }
            EditText input=new EditText(this);
            input.setSingleLine();
            input.setFilters(new InputFilter[]{new InputFilter.LengthFilter(14)});
            AlertDialog dialog=new AlertDialog.Builder(this).setTitle("New player").setView(input)
                    .setPositiveButton("OK",null).setNegativeButton("Cancel",null).show();
            dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
                String name=input.getText().toString().trim();
                if (name.isEmpty()) { input.setError("Enter a name"); return; }
                for (int i=0;i<count;i++) if (names[i].equalsIgnoreCase(name)) {
                    input.setError("That name is in use");
                    return;
                }
                new PlaySave(prefs,folder,index).name(name);
                prefs.edit().putInt(playerKey+":count",count+1).apply();
                dialog.dismiss();
                switchPlayer(index);
            });
        }).show();
    }

    private void switchPlayer(int index) {
        prefs.edit().putInt(playerKey,index).apply();
        save=new PlaySave(prefs,folder,index);
        home();
    }

    private void highScores() {
        List<PlaySave> players=new ArrayList<>();
        for (int i=0;i<prefs.getInt(playerKey+":count",1);i++) players.add(new PlaySave(prefs,folder,i));
        players.sort((a,b) -> Integer.compare(b.score(),a.score()));
        String[] rows=new String[players.size()];
        for (int i=0;i<rows.length;i++) {
            PlaySave entry=players.get(i);
            rows[i]=String.format(Locale.ROOT,"%d.  %s     %,d",i+1,entry.name(),entry.score());
        }
        new AlertDialog.Builder(this).setTitle("High Score").setItems(rows,null).setPositiveButton("Close",null).show();
    }

    private void options() {
        String[] keys={PlayAudio.MUSIC,PlayAudio.EFFECTS,PlayAudio.GUIDE};
        boolean[] values=new boolean[keys.length];
        for (int i=0;i<values.length;i++) values[i]=prefs.getBoolean(keys[i],!keys[i].equals(PlayAudio.GUIDE));
        AlertDialog.Builder options=new AlertDialog.Builder(this).setTitle("Options")
                .setMultiChoiceItems(new String[]{"Music","Sound effects","Penguin voice"},values,(d,i,checked) -> {
                    prefs.edit().putBoolean(keys[i],checked).apply();
                    if (menuAudio!=null && i==0) { menuAudio.pause(); if (resumed) menuAudio.resume(); }
                }).setPositiveButton("Done",null);
        if (game!=null) showPaused(options);
        else options.setNeutralButton("Viewer",(d,i) -> viewer(null))
                .setNegativeButton("Choose data folder",(d,i) -> pick()).show();
    }

    private void play() {
        String last=save.stage();
        if (last==null) { newGame(); return; }
        new AlertDialog.Builder(this).setTitle(save.name())
                .setPositiveButton("Continue "+last,(dialog,i) -> load(last,null,true))
                .setNegativeButton("New game",(dialog,i) -> newGame())
                .setNeutralButton("Map",(dialog,i) -> travel(last,null)).show();
    }

    private void newGame() {
        if (!themed) { load(GameFolder.FIRST,null,false); return; }
        narrative(false);
    }

    private void narrative(boolean ending) {
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        show(text("Loading story...",18));
        worker.execute(() -> {
            try {
                boolean available=data.has(ending ? "story/epilog0.ini" : "story/scene_0.ini");
                StoryScreen.Reel reel=!available ? null : ending ? StoryScreen.ending(data) : StoryScreen.opening(data);
                runOnUiThread(() -> {
                    if (ticket!=generation) return;
                    Runnable next=() -> {
                        if (ticket!=generation) return;
                        if (!ending) load(GameFolder.FIRST,null,false);
                        else if (reel!=null && reel.victory!=null)
                            show(new MenuScreen.Victory(this,reel.victory,() -> { home(); highScores(); }));
                        else home();
                    };
                    if (reel==null) { message("No story files in this folder."); next.run(); }
                    else show(new StoryScreen(this,reel,this::home,next));
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot read story",e);
            }
        });
    }

    private void viewer(Bundle state) {
        stopMenuAudio();
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        show(text("Opening terrain...",18));
        worker.execute(() -> {
            try {
                NativeLevel opened=data.load();
                float[] player;
                int[] bounds;
                try { player=opened.playerAnchor(); bounds=opened.bounds(); }
                catch (IOException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket!=generation) { opened.close(); return; }
                    level=opened;
                    boolean hasPlayer=player.length==2;
                    float x=hasPlayer ? player[0] : -1344,y=hasPlayer ? player[1] : -24;
                    LinearLayout panel=new LinearLayout(this);
                    panel.setOrientation(LinearLayout.VERTICAL);
                    LinearLayout bar=new LinearLayout(this);
                    bar.addView(button("Choose data folder",this::pick),new LinearLayout.LayoutParams(0,-2,1));
                    bar.addView(button("Tile pair",() -> terrain.focusPair()));
                    if (hasPlayer) bar.addView(button("Alex",() -> terrain.focusAt(x,y)));
                    panel.addView(bar);
                    panel.addView(text(hasPlayer ? "Level 1: Alex at the start  |  Drag to pan" :
                            "Terrain only: copy the WRF file and hero assets.",14));
                    terrain=new TerrainView(this,level,bounds,worker,this::message,
                            state==null ? x : state.getFloat("x",x),state==null ? y : state.getFloat("y",y));
                    panel.addView(terrain,new LinearLayout.LayoutParams(-1,0,1));
                    if (themed || hasPlayer) panel.addView(button(themed ? "Home" : save.stage()==null ? "Play level 1" : "Play",
                            themed ? this::home : this::play));
                    show(panel);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> { if (ticket==generation) setup("Cannot load terrain: "+e.getMessage()); });
            }
        });
    }

    private void showPaused(AlertDialog.Builder builder) {
        if (game==null || gameDialog!=null) return;
        game.pauseGame();
        gameDialog=builder.create();
        gameDialog.setOnDismissListener(dialog -> {
            if (dialog!=gameDialog) return;
            gameDialog=null;
            if (resumed && game!=null) game.resumeGame();
        });
        gameDialog.show();
    }

    private void pauseMenu() {
        if (game==null || gameDialog!=null) return;
        game.saveNow();
        String[] items=themed ? new String[]{"Resume","Respawn","Replay","Levels","Options","Island","Viewer","Home"} :
                new String[]{"Resume","Respawn","Replay","Levels","Options","Viewer"};
        showPaused(new AlertDialog.Builder(this).setTitle("Paused")
                .setOnKeyListener((dialog,key,event) -> {
                    if (key!=KeyEvent.KEYCODE_BUTTON_START && key!=KeyEvent.KEYCODE_P) return false;
                    if (event.getAction()==KeyEvent.ACTION_DOWN && event.getRepeatCount()==0) dialog.dismiss();
                    return true;
                })
                .setItems(items,(dialog,index) -> {
                    gameDialog=null;
                    switch (items[index]) {
                        case "Levels": chooseLevel(); return;
                        case "Options": options(); return;
                        case "Viewer": viewer(null); return;
                        case "Island": island(save.stage(),null); return;
                        case "Home": home(); return;
                        case "Replay": game.replay(); break;
                        case "Respawn":
                            if (resumed) game.resumeGame();
                            game.requestRespawn();
                            return;
                    }
                    if (resumed) game.resumeGame();
                }));
    }

    private void chooseLevel() {
        if (stages.isEmpty()) {
            message("No complete MAP/WRF pairs in this folder.");
            home();
            return;
        }
        String[] labels=new String[stages.size()];
        for (int i=0;i<labels.length;i++) labels[i]=save.label(stages.get(i));
        int selected=Math.max(0,stages.indexOf(save.stage()));
        AlertDialog.Builder picker=new AlertDialog.Builder(this).setTitle("Play a local level")
                .setSingleChoiceItems(labels,selected,(dialog,i) -> ((AlertDialog)dialog)
                        .getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(save.has(stages.get(i))))
                .setPositiveButton("Continue",(dialog,i) -> load(
                        stages.get(((AlertDialog)dialog).getListView().getCheckedItemPosition()),null,true))
                .setNegativeButton("Start level",(dialog,i) -> load(
                        stages.get(((AlertDialog)dialog).getListView().getCheckedItemPosition()),null,false))
                .setNeutralButton("Cancel",null);
        if (game!=null) showPaused(picker);
        else {
            gameDialog=picker.show();
            gameDialog.setOnDismissListener(dialog -> {
                if (dialog==gameDialog) { gameDialog=null; home(); }
            });
        }
        gameDialog.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(save.has(stages.get(selected)));
    }

    private void complete(String stage,String next,NativeLevel.Progress progress) {
        AlertDialog.Builder result=new AlertDialog.Builder(this).setTitle("Level "+stage+" complete!")
                .setMessage("Money: "+progress.score+
                        (progress.required>0 ? "\nTreasure: "+progress.treasure+" / "+progress.required :
                                "\nCoins: "+progress.coins+" / "+progress.totalCoins)+
                        "\nStars: "+progress.starCount()+" / "+Integer.bitCount(progress.starSlots)+
                        "\nSecrets: "+progress.secrets+" / "+progress.totalSecrets+
                        "\nEnemies defeated: "+progress.defeated+" / "+progress.totalEnemies+
                        String.format(Locale.ROOT,"\nTime: %02d:%02d",progress.seconds/60,progress.seconds%60))
                .setNegativeButton("Replay",(dialog,which) -> game.replay())
                .setNeutralButton(themed ? "Home" : "Viewer",(dialog,which) -> home());
        if (next!=null) result.setPositiveButton("Next: "+next,(dialog,which) -> {
            if (!themed) load(next,progress,false);
            else if (GameFolder.FIRST.equals(stage) && save.firstVisit()) island(next,progress);
            else travel(next,progress);
        });
        else if (themed && !route.main.isEmpty() && stage.equals(route.main.get(route.main.size()-1)))
            result.setPositiveButton("Finish",(dialog,which) -> narrative(true));
        else if (themed) result.setPositiveButton("Map",(dialog,which) -> travel(stage,null));
        showPaused(result);
    }

    private void failure(int ticket,String reason,Exception error) {
        runOnUiThread(() -> {
            if (ticket!=generation) return;
            message(reason+": "+error.getMessage());
            home();
        });
    }

    private void travel(String target,NativeLevel.Progress carry) {
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        GameFolder.Route world=route;
        List<String> available=stages;
        show(text("Opening map...",18));
        worker.execute(() -> {
            try {
                if (Collections.disjoint(world.stops.keySet(),available) ||
                        !data.has("design0/map00.jpg") || !data.has("images/map/top.gif")) {
                    runOnUiThread(() -> {
                        if (ticket!=generation) return;
                        message("No map art available. Use the full data folder for the world map.");
                        if (carry!=null) load(target,carry,false);
                        else chooseLevel();
                    });
                    return;
                }
                ScreenArt art=ScreenArt.map(data);
                PlayAudio music=menuAudio==null ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (ticket!=generation) { if (music!=null) music.close(); return; }
                    if (music!=null) menuAudio=music;
                    if (resumed && menuAudio!=null) menuAudio.resume();
                    show(new TravelScreen(this,art,world,available,save,target,this::home,
                            () -> island(target,carry),id -> {
                                if (id.equals(target) && carry!=null) load(id,carry,false);
                                else if (!save.has(id)) load(id,null,false);
                                else new AlertDialog.Builder(this).setTitle(art.labels.get(id))
                                        .setPositiveButton("Continue",(d,i) -> load(id,null,true))
                                        .setNegativeButton("Start level",(d,i) -> load(id,null,false)).show();
                            }));
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot load map",e);
            }
        });
    }

    private void island(String target,NativeLevel.Progress carry) {
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        PlaySave player=save;
        show(text("Opening island...",18));
        worker.execute(() -> {
            try {
                ScreenArt art=ScreenArt.island(data,player);
                PlayAudio music=menuAudio==null ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (ticket!=generation) { if (music!=null) music.close(); return; }
                    if (music!=null) menuAudio=music;
                    if (resumed && menuAudio!=null) menuAudio.resume();
                    show(new IslandScreen(this,art,player,this::home,() -> travel(target,carry),
                            (part,tier) -> buy(part,tier,target,carry)));
                    if (player.firstVisit()) {
                        new AlertDialog.Builder(this).setTitle("Your island").setMessage(art.labels.get("help"))
                                .setPositiveButton("OK",(d,i) -> player.visited()).show();
                    }
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot load island",e);
            }
        });
    }

    private void buy(String part,int tier,String target,NativeLevel.Progress carry) {
        if (save.balance()<PlaySave.PRICE) {
            message("Collect "+(PlaySave.PRICE-save.balance())+" more to afford this upgrade.");
            return;
        }
        int ticket=generation;
        PlaySave player=save;
        String name=IslandScreen.NAMES[java.util.Arrays.asList(ScreenArt.PARTS).indexOf(part)];
        new AlertDialog.Builder(this).setTitle(name+" - tier "+(tier+1))
                .setMessage("Spend "+PlaySave.PRICE+" of "+player.balance()+"?")
                .setNegativeButton("Cancel",null).setPositiveButton("Buy",(d,i) -> worker.execute(() -> {
                    try {
                        player.buy(part,tier);
                        runOnUiThread(() -> { if (ticket==generation) island(target,carry); });
                    } catch (IOException e) {
                        runOnUiThread(() -> { if (ticket==generation) message(e.getMessage()); });
                    }
                })).show();
    }

    private void load(String stage,NativeLevel.Progress previous,boolean restore) {
        releaseLevel();
        stopMenuAudio();
        int ticket=++generation;
        GameFolder data=source;
        PlaySave playerSave=save;
        boolean full=themed;
        List<String> available=stages;
        show(text("Loading level "+stage+"...",18));
        worker.execute(() -> {
            try {
                String next=data.next(stage,available);
                ScreenArt.Loading artwork=full ? new ScreenArt.Loading(data,stage) : null;
                if (artwork!=null) runOnUiThread(() -> {
                    if (ticket==generation) show(new MenuScreen.Loading(this,artwork,this::enter));
                });
                NativeLevel opened=data.load(stage,true,previous,percent -> runOnUiThread(() -> {
                    if (ticket==generation && display.getChildAt(0) instanceof MenuScreen.Loading)
                        ((MenuScreen.Loading)display.getChildAt(0)).progress(percent);
                }));
                PlayHud hud;
                PlayAudio sound;
                StoryScreen.Reel dialogue;
                try {
                    if (restore) playerSave.restore(stage,opened);
                    hud=data.loadHud(stage,opened);
                    dialogue=full && !restore ? StoryScreen.conversation(data,stage,opened) : null;
                    sound=new PlayAudio(getApplicationContext(),data,data.musicTrack(stage,opened.progress().limit>0),prefs);
                } catch (IOException | SecurityException | IllegalArgumentException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket!=generation) { sound.close(); opened.close(); return; }
                    level=opened;
                    pendingAudio=sound;
                    Runnable begin=() -> {
                        if (ticket!=generation || game!=null) return;
                        pendingAudio=null;
                        game=new PlaySurface(this,opened,hud,sound,stage,playerSave,worker,this::message,
                                p -> ((PlayDeck)game.getParent()).showControls(p.outcome==NativeLevel.PLAYING),
                                p -> complete(stage,next,p),this::pauseMenu);
                        show(new PlayDeck(game));
                        if (resumed) game.resumeGame();
                    };
                    ready=dialogue==null ? begin : () -> show(new StoryScreen(this,dialogue,this::home,begin));
                    if (artwork==null) enter();
                    else ((MenuScreen.Loading)display.getChildAt(0)).progress(100);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot load level "+stage,e);
            }
        });
    }

    private void enter() {
        if (ready==null) return;
        Runnable begin=ready;
        ready=null;
        begin.run();
    }

    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        if (story!=null) story.running(true);
        if (menuAudio!=null) menuAudio.resume();
        if (game!=null && gameDialog==null) game.resumeGame();
    }

    @Override protected void onPause() {
        resumed=false;
        if (story!=null) story.running(false);
        if (menuAudio!=null) menuAudio.pause();
        if (game!=null) { game.pauseGame(); game.saveNow(); }
        super.onPause();
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (Build.VERSION.SDK_INT<33 && e.getKeyCode()==KeyEvent.KEYCODE_BACK) {
            if (e.getAction()==KeyEvent.ACTION_UP && !e.isCanceled()) back();
            return true;
        }
        if (game!=null && game.handleKey(e)) return true;
        if (story!=null || display.getChildAt(0) instanceof MenuScreen.Loading) {
            int k=e.getKeyCode();
            if (k==KeyEvent.KEYCODE_SPACE || k==KeyEvent.KEYCODE_BUTTON_A || k==KeyEvent.KEYCODE_BUTTON_START) {
                if (e.getAction()==KeyEvent.ACTION_DOWN && e.getRepeatCount()==0) {
                    if (story==null) enter();
                    else if (k==KeyEvent.KEYCODE_BUTTON_START) story.finish();
                    else story.advance();
                }
                return true;
            }
        }
        return super.dispatchKeyEvent(e);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (game!=null && game.handleMotion(e)) return true;
        return super.dispatchGenericMotionEvent(e);
    }

    private void back() {
        if (game!=null) pauseMenu();
        else if (display.getChildAt(0) instanceof MenuScreen.Home) confirmQuit();
        else if (source==null || (!themed && terrain!=null)) finish();
        else home();
    }

    private void releaseGrant(Uri uri) {
        for (android.content.UriPermission p:getContentResolver().getPersistedUriPermissions())
            if (p.isReadPermission() && uri.equals(p.getUri())) {
                getContentResolver().releasePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);
                return;
            }
    }

    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        if (terrain!=null) {
            state.putBoolean("viewer",true);
            state.putFloat("x",terrain.centerX());
            state.putFloat("y",terrain.centerY());
        }
    }

    @Override protected void onDestroy() {
        ++generation;
        releaseLevel();
        stopMenuAudio();
        worker.shutdown();
        super.onDestroy();
    }
}
