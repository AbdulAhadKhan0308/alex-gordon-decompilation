package org.alexgordon.terrain;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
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
import android.view.Window;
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

public class TerrainActivity extends Activity {
    private static final int PICK=1;
    static final String PREFS="terrain", TREE="data-tree";
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private SharedPreferences prefs;
    private FrameLayout display;
    private Uri folder;
    private GameFolder source;
    private List<String> stages=Collections.emptyList();
    private GameFolder.Route route;
    private boolean themed,resumed,hasBundle;
    private String playerKey;
    private PlaySave save;
    private TerrainView terrain;
    private PlaySurface game;
    private NativeLevel level;
    private ScreenArt playPanels;
    private PlayAudio pendingAudio,menuAudio;
    private StoryScreen story;
    private int generation;
    private Dialog gameDialog;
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
        immersive(getWindow());
        if (Build.VERSION.SDK_INT>=33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,this::back);
        try {
            hasBundle=GameFolder.hasBundle(getAssets());
        } catch (IOException e) {
            setup("Cannot check built-in game data: "+e.getMessage());
            return;
        }
        Uri saved=Uri.parse(prefs.getString(TREE,GameFolder.BUNDLED.toString()));
        if (hasBundle || !GameFolder.BUNDLED.equals(saved)) connect(saved,state);
        else setup("Choose the game's data folder to get started.");
    }

    private void immersive(Window window) {
        if (Build.VERSION.SDK_INT>=30) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller=window.getInsetsController();
            if (controller!=null) {
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                controller.hide(WindowInsets.Type.systemBars());
            }
        } else {
            window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
                    View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                    View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        }
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) immersive(getWindow());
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
        if (hasBundle && !GameFolder.BUNDLED.equals(folder)) {
            new AlertDialog.Builder(this).setTitle("Game data")
                    .setItems(new String[]{"Use built-in data","Choose data folder"},(d,index) -> {
                        if (index==0) connect(GameFolder.BUNDLED,null);
                        else pickFolder();
                    }).show();
        } else pickFolder();
    }

    private void pickFolder() {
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
                boolean bundled=GameFolder.BUNDLED.equals(uri);
                GameFolder data=new GameFolder(this,uri);
                if (!data.has("maps/map1-1.map")) throw new IOException(bundled ?
                        "Built-in data is missing maps/map1-1.map." : "Select data, not the maps folder.");
                List<String> available=data.stages();
                GameFolder.Route world=data.route();
                boolean full=available.contains(GameFolder.FIRST) && data.has("images/menu/sky_back.jpg") &&
                        data.has("images/buttons/knopka.jpg");
                runOnUiThread(() -> {
                    if (ticket!=generation) return;
                    if (!bundled) {
                        try {
                            getContentResolver().takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION);
                        } catch (SecurityException e) {
                            setup("Could not keep read access. Choose a local data folder.");
                            return;
                        }
                    }
                    String previous=prefs.getString(TREE,null);
                    prefs.edit().putString(TREE,uri.toString()).apply();
                    if (previous!=null && !previous.equals(uri.toString()) && !previous.equals(GameFolder.BUNDLED.toString()))
                        releaseGrant(Uri.parse(previous));
                    folder=uri; source=data; stages=available; route=world; themed=full;
                    playerKey="player:"+uri;
                    save=new PlaySave(prefs,uri,prefs.getInt(playerKey,0));
                    if (full && (state==null || !state.getBoolean("viewer"))) home(true,null);
                    else viewer(state);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                runOnUiThread(() -> { if (ticket==generation) setup("Cannot open folder: "+e.getMessage()); });
            }
        });
    }

    private void releaseLevel() {
        ready=null;
        playPanels=null;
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

    private boolean openMenu(int ticket,PlayAudio music) {
        if (ticket!=generation) { if (music!=null) music.close(); return false; }
        if (music!=null) menuAudio=music;
        if (resumed && menuAudio!=null) menuAudio.resume();
        return true;
    }

    private void home() { home(false,null); }

    private void home(boolean opening,Runnable onReady) {
        if (!themed) { viewer(null); return; }
        releaseLevel();
        int ticket=++generation;
        show(text("Loading menu...",18));
        GameFolder data=source;
        boolean needMusic=menuAudio==null;
        worker.execute(() -> {
            try {
                boolean splash=opening && data.has("images/menu/loading_back.jpg");
                if (splash) {
                    ScreenArt startup=ScreenArt.startup(data);
                    runOnUiThread(() -> {
                        if (ticket==generation) show(new MenuScreen.Startup(this,startup));
                    });
                }
                ScreenArt art=data.home(!splash ? null : percent -> runOnUiThread(() -> {
                    if (ticket==generation && display.getChildAt(0) instanceof MenuScreen.Startup)
                        ((MenuScreen.Startup)display.getChildAt(0)).progress(percent);
                }));
                PlayAudio music=needMusic ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (!openMenu(ticket,music)) return;
                    show(new MenuScreen.Home(this,art,save.name(),this::selectHome));
                    if (onReady!=null) onReady.run();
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

    private Dialog panel() {
        Dialog dialog=new Dialog(this,android.R.style.Theme_Translucent_NoTitleBar_Fullscreen);
        dialog.setOwnerActivity(this);
        dialog.setOnShowListener(d -> immersive(dialog.getWindow()));
        return dialog;
    }

    private void prompt(ScreenArt art,String text,boolean confirm,Runnable accept) {
        Dialog dialog=panel();
        dialog.setContentView(new MenuScreen.Prompt(this,art,text,() -> {
            dialog.dismiss();
            if (accept!=null) accept.run();
        },confirm ? dialog::dismiss : null));
        dialog.show();
    }

    private void confirmQuit() {
        ScreenArt art=((MenuScreen.Home)display.getChildAt(0)).art;
        prompt(art,art.labels.get("quit"),true,this::finish);
    }

    private void choices(String title,String[] labels,java.util.function.IntConsumer choose) {
        ScreenArt art=((MenuScreen)display.getChildAt(0)).art;
        Dialog dialog=panel();
        dialog.setContentView(new MenuScreen.Choices(this,art,title,labels,choose==null ? null : index -> {
            dialog.dismiss();
            choose.accept(index);
        },dialog::dismiss));
        dialog.show();
    }

    private void players() {
        int count=prefs.getInt(playerKey+":count",1);
        String[] names=new String[count+1];
        for (int i=0;i<count;i++) names[i]=new PlaySave(prefs,folder,i).name();
        names[count]="New player";
        choices("Choose a player",names,index -> {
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
        });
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
        choices("High Score",rows,null);
    }

    private void options() {
        String[] keys={PlayAudio.MUSIC,PlayAudio.EFFECTS,PlayAudio.GUIDE};
        String[] labels={"Music","Sound effects","Penguin voice"};
        boolean[] values=new boolean[keys.length];
        for (int i=0;i<values.length;i++) values[i]=prefs.getBoolean(keys[i],!keys[i].equals(PlayAudio.GUIDE));
        java.util.function.BiConsumer<Integer,Boolean> toggle=(i,checked) -> {
            prefs.edit().putBoolean(keys[i],checked).apply();
            if (menuAudio!=null && i==0) { menuAudio.pause(); if (resumed) menuAudio.resume(); }
        };
        ScreenArt art=game==null ? ((MenuScreen.Home)display.getChildAt(0)).art : playPanels;
        if (art==null) {
            showPaused(new AlertDialog.Builder(this).setTitle("Options")
                    .setMultiChoiceItems(labels,values,(d,i,checked) -> toggle.accept(i,checked))
                    .setPositiveButton("Done",null).create());
            return;
        }
        Dialog dialog=panel();
        dialog.setContentView(new MenuScreen.Options(this,art,labels,values,toggle,dialog::dismiss,
                game==null ? () -> { dialog.dismiss(); pick(); } : null,
                game==null ? () -> { dialog.dismiss(); viewer(null); } : null));
        if (game==null) dialog.show();
        else showPaused(dialog);
    }

    private void play() {
        String last=save.stage();
        if (last==null) { newGame(); return; }
        if (themed) {
            choices(save.name(),new String[]{"Continue "+last,"Map","New game"},index -> {
                if (index==0) load(last,null,true);
                else if (index==1) travel(last,null);
                else newGame();
            });
            return;
        }
        new AlertDialog.Builder(this).setTitle(save.name())
                .setPositiveButton("Continue "+last,(dialog,i) -> load(last,null,true))
                .setNegativeButton("New game",(dialog,i) -> newGame())
                .setNeutralButton("Levels",(dialog,i) -> chooseLevel()).show();
    }

    private void newGame() {
        if (!themed) { load(GameFolder.FIRST,null,false); return; }
        narrative("scene_0",StoryScreen::opening,() -> load(GameFolder.FIRST,null,false));
    }

    private interface ReadStory {
        StoryScreen.Reel read(GameFolder folder) throws IOException;
    }

    private void narrative(String first,ReadStory read,Runnable next) {
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        show(text("Loading story...",18));
        worker.execute(() -> {
            try {
                StoryScreen.Reel reel=data.has("story/"+first+".ini") ? read.read(data) : null;
                runOnUiThread(() -> {
                    if (ticket!=generation) return;
                    if (reel==null) { message("Missing story: "+first); next.run(); return; }
                    show(new StoryScreen(this,reel,this::home,() -> {
                        if (ticket!=generation) return;
                        if (reel.victory!=null) show(new MenuScreen.Victory(this,reel.victory,next));
                        else next.run();
                    }));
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

    private void showPaused(Dialog panel) {
        if (game==null || gameDialog!=null) return;
        game.pauseGame();
        gameDialog=panel;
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
        Dialog pause;
        if (playPanels!=null) {
            pause=panel();
            pause.setContentView(new MenuScreen.Pause(this,playPanels,items,this::pauseAction));
        } else {
            pause=new AlertDialog.Builder(this).setTitle("Paused")
                    .setItems(items,(dialog,index) -> pauseAction(items[index])).create();
        }
        pause.setOnKeyListener((dialog,key,event) -> {
            if (key!=KeyEvent.KEYCODE_BUTTON_START && key!=KeyEvent.KEYCODE_P) return false;
            if (event.getAction()==KeyEvent.ACTION_DOWN && event.getRepeatCount()==0) dialog.dismiss();
            return true;
        });
        showPaused(pause);
    }

    private void pauseAction(String action) {
        gameDialog.setOnDismissListener(null);
        gameDialog.dismiss();
        gameDialog=null;
        switch (action) {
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
    }

    private void chooseLevel() {
        if (stages.isEmpty()) {
            message("No complete MAP/WRF pairs in this folder.");
            home();
            return;
        }
        String[] labels=new String[stages.size()];
        boolean[] unlocked=new boolean[labels.length];
        for (int i=0;i<labels.length;i++) {
            String id=stages.get(i);
            GameFolder.Stop stop=route.stops.get(id);
            labels[i]=save.label(id);
            unlocked[i]=!themed || stop==null || (save.reachable(stop) && !save.needsStars(stop));
            if (!unlocked[i]) labels[i]+=save.reachable(stop) ? "   Buy on map: "+stop.cost+" stars" : "   Locked";
        }
        int selected=Math.max(0,stages.indexOf(save.stage()));
        AlertDialog picker=new AlertDialog.Builder(this).setTitle("Play a local level")
                .setSingleChoiceItems(labels,selected,(dialog,i) -> {
                    AlertDialog list=(AlertDialog)dialog;
                    list.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(save.has(stages.get(i)));
                    list.getButton(AlertDialog.BUTTON_NEGATIVE).setEnabled(unlocked[i]);
                })
                .setPositiveButton("Continue",(dialog,i) -> load(
                        stages.get(((AlertDialog)dialog).getListView().getCheckedItemPosition()),null,true))
                .setNegativeButton("Start level",(dialog,i) -> load(
                        stages.get(((AlertDialog)dialog).getListView().getCheckedItemPosition()),null,false))
                .setNeutralButton("Cancel",null).create();
        if (game!=null) showPaused(picker);
        else {
            gameDialog=picker;
            picker.show();
            gameDialog.setOnDismissListener(dialog -> {
                if (dialog==gameDialog) { gameDialog=null; home(); }
            });
        }
        picker.getButton(AlertDialog.BUTTON_POSITIVE).setEnabled(save.has(stages.get(selected)));
        picker.getButton(AlertDialog.BUTTON_NEGATIVE).setEnabled(unlocked[selected]);
    }

    private void complete(String stage,String next,NativeLevel.Progress progress,ScreenArt art) {
        if (themed && !route.main.isEmpty() && stage.equals(route.main.get(route.main.size()-1))) {
            narrative("epilog0",StoryScreen::ending,() -> home(false,this::highScores));
            return;
        }
        int money=save.money(stage,progress);
        if (art!=null) {
            Dialog result=panel();
            result.setContentView(new ResultScreen(this,art,stage,money,progress,this::home,
                    () -> afterLevel(stage,next,progress),() -> { game.replay(); result.dismiss(); }));
            showPaused(result);
            return;
        }
        AlertDialog.Builder result=new AlertDialog.Builder(this).setTitle("Level "+stage+
                        (progress.timedOut() ? " - time is up" : " complete!"))
                .setMessage("Money: "+money+
                        (progress.required>0 ? "\nTreasure: "+progress.treasure+" / "+progress.required :
                                "\nCoins: "+progress.coins+" / "+progress.totalCoins)+
                        "\nStars: "+progress.resultStars()+" / "+
                        (progress.bonus ? NativeLevel.Progress.BONUS_STARS : Integer.bitCount(progress.starSlots))+
                        "\nSecrets: "+progress.secrets+" / "+progress.totalSecrets+
                        "\nEnemies defeated: "+progress.defeated+" / "+progress.totalEnemies+
                        String.format(Locale.ROOT,"\nTime: %02d:%02d",progress.seconds/60,progress.seconds%60))
                .setNegativeButton("Replay",(dialog,which) -> game.replay())
                .setNeutralButton(themed ? "Home" : "Viewer",(dialog,which) -> home());
        if (next!=null) result.setPositiveButton("Next: "+next,(dialog,which) -> afterLevel(stage,next,progress));
        else if (themed) result.setPositiveButton("Map",(dialog,which) -> travel(stage,null));
        showPaused(result.create());
    }

    private void afterLevel(String stage,String next,NativeLevel.Progress progress) {
        if (next==null) { travel(stage,null); return; }
        if (!themed) { load(next,progress,false); return; }
        if (GameFolder.FIRST.equals(stage) && save.firstVisit()) { island(next,progress); return; }
        GameFolder.Stop destination=route.stops.get(next);
        if (!progress.bonus && destination!=null && destination.bonus) {
            String chapter=StoryScreen.amuletChapter(destination.area);
            if (chapter!=null) {
                narrative(chapter,data -> StoryScreen.amulet(data,chapter),() -> travel(next,progress));
                return;
            }
            message("No amulet chapter for area "+destination.area);
        }
        travel(next,progress);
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
        PlaySave player=save;
        boolean needMusic=menuAudio==null;
        show(text("Opening map...",18));
        worker.execute(() -> {
            try {
                if (Collections.disjoint(world.stops.keySet(),available) ||
                        !data.has("design0/map00.jpg") || !data.has("images/map/top.gif")) {
                    runOnUiThread(() -> {
                        if (ticket!=generation) return;
                        message("No map art available. Use the full data folder for the world map.");
                        GameFolder.Stop stop=world.stops.get(target);
                        if (carry!=null && (stop==null || (player.reachable(stop) && !player.needsStars(stop))))
                            load(target,carry,false);
                        else chooseLevel();
                    });
                    return;
                }
                ScreenArt art=ScreenArt.map(data,player);
                PlayAudio music=needMusic ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (!openMenu(ticket,music)) return;
                    show(new TravelScreen(this,art,world,available,save,target,this::home,
                            id -> island(id,carry),id -> {
                                GameFolder.Stop stop=world.stops.get(id);
                                if (!save.reachable(stop)) message(art.labels.get("map_not_available"));
                                else if (save.needsStars(stop)) buyLevel(art,stop);
                                else if (!save.has(id) || (id.equals(target) && carry!=null)) load(id,carry,false);
                                else choices(art.labels.get(id),new String[]{"Continue","Start level"},
                                        index -> load(id,null,index==0));
                            }));
                    GameFolder.Stop stop=world.stops.get(target);
                    if (carry!=null && stop!=null && save.reachable(stop) && save.needsStars(stop) &&
                            save.starBalance(world)>=stop.cost) buyLevel(art,stop);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot load map",e);
            }
        });
    }

    private void buyLevel(ScreenArt art,GameFolder.Stop stop) {
        int ticket=generation;
        PlaySave player=save;
        GameFolder.Route world=route;
        if (player.starBalance(world)<stop.cost) {
            prompt(art,art.labels.get("txtBuyNotStar"),false,null);
            return;
        }
        String question=art.labels.get("txtBuyLevelMsg0")+" "+stop.cost+" "+art.labels.get("txtBuyLevelMsg1");
        prompt(art,question,true,() -> worker.execute(() -> {
            try {
                player.unlock(world,stop);
                runOnUiThread(() -> {
                    if (ticket==generation && display.getChildAt(0) instanceof TravelScreen)
                        ((TravelScreen)display.getChildAt(0)).unlock(stop,player.starBalance(world));
                });
            } catch (IOException e) {
                runOnUiThread(() -> { if (ticket==generation) message(e.getMessage()); });
            }
        }));
    }

    private void island(String target,NativeLevel.Progress carry) {
        releaseLevel();
        int ticket=++generation;
        GameFolder data=source;
        PlaySave player=save;
        boolean needMusic=menuAudio==null;
        show(text("Opening island...",18));
        worker.execute(() -> {
            try {
                ScreenArt art=ScreenArt.island(data,player);
                PlayAudio music=needMusic ? new PlayAudio(getApplicationContext(),data,"menu",prefs) : null;
                runOnUiThread(() -> {
                    if (!openMenu(ticket,music)) return;
                    show(new IslandScreen(this,art,player,this::home,() -> travel(target,carry),
                            offer -> buy(art,offer,target,carry)));
                    if (player.firstVisit()) prompt(art,art.labels.get("help"),false,player::visited);
                });
            } catch (IOException | SecurityException | IllegalArgumentException e) {
                failure(ticket,"Cannot load island",e);
            }
        });
    }

    private void buy(ScreenArt art,ScreenArt.Upgrade offer,String target,NativeLevel.Progress carry) {
        if (save.balance()<offer.cost) {
            prompt(art,"Collect "+(offer.cost-save.balance())+" more to afford this upgrade.",false,null);
            return;
        }
        int ticket=generation;
        PlaySave player=save;
        String name=IslandScreen.NAMES[java.util.Arrays.asList(ScreenArt.PARTS).indexOf(offer.part)];
        String question=name+" - tier "+offer.tier+". Spend "+offer.cost+" of "+player.balance()+"?";
        prompt(art,question,true,() -> worker.execute(() -> {
            try {
                player.buy(offer);
                runOnUiThread(() -> { if (ticket==generation) island(target,carry); });
            } catch (IOException e) {
                runOnUiThread(() -> { if (ticket==generation) message(e.getMessage()); });
            }
        }));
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
                GameFolder.Route world=data.route();
                String next=full && world.stops.containsKey(stage) ?
                        world.nextOnMap(stage,available) : data.next(stage,available);
                ScreenArt.Loading artwork=full && data.has("images/menu/loading"+stage.substring(0,stage.indexOf('-'))+".jpg") ?
                        new ScreenArt.Loading(data,stage) : null;
                if (full && artwork==null) runOnUiThread(() -> {
                    if (ticket==generation) message("Missing loading artwork for "+stage+". Using the basic loader.");
                });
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
                ScreenArt results;
                try {
                    if (restore) playerSave.restore(stage,opened);
                    hud=data.loadHud(stage,opened);
                    dialogue=full && !restore ? StoryScreen.conversation(data,stage,opened) : null;
                    results=full && data.has("images/menu/dialog_big.jpg") ?
                            ScreenArt.results(data,opened.progress().bonus) : null;
                    sound=new PlayAudio(getApplicationContext(),data,data.musicTrack(stage,opened.progress().limit>0),prefs);
                } catch (IOException | SecurityException | IllegalArgumentException e) { opened.close(); throw e; }
                runOnUiThread(() -> {
                    if (ticket!=generation) { sound.close(); opened.close(); return; }
                    level=opened;
                    pendingAudio=sound;
                    Runnable begin=() -> {
                        if (ticket!=generation || game!=null) return;
                        pendingAudio=null;
                        playPanels=results;
                        game=new PlaySurface(this,opened,hud,sound,stage,playerSave,worker,this::message,
                                p -> ((PlayDeck)game.getParent()).showControls(p.outcome==NativeLevel.PLAYING),
                                p -> complete(stage,next,p,results),this::pauseMenu);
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
