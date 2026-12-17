package org.alexgordon.terrain;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.AssetFileDescriptor;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.media.SoundPool;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import java.io.IOException;
import java.util.BitSet;

/** Open local Ogg files on the level worker. Playback and focus changes run on the UI thread. */
final class PlayAudio implements AutoCloseable {
    static final String MUSIC="play-music", EFFECTS="play-effects", GUIDE="play-guide";
    private static final String TAG="PlayAudio";
    private static final AudioAttributes ATTRIBUTES=new AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
    private final AudioManager manager;
    private final AudioFocusRequest focus;
    private final SharedPreferences prefs;
    private final int[] samples;
    private final BitSet loaded=new BitSet();
    private MediaPlayer music;
    private SoundPool effects;
    private boolean active, focused, musicEnabled, effectsEnabled, guideEnabled;
    private int guide=-1;

    PlayAudio(Context context,GameFolder folder,String track,SharedPreferences settings) throws IOException {
        manager=context.getSystemService(AudioManager.class);
        prefs=settings;
        focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(ATTRIBUTES)
                .setOnAudioFocusChangeListener(this::onFocus,new Handler(Looper.getMainLooper())).build();
        String[] keys=track.equals("menu") ? new String[0] : NativeLevel.soundKeys();
        samples=new int[keys.length];
        loadMusic(folder,track);
        for (int i=0;i<keys.length;i++) {
            loadEffect(folder,keys[i],i);
            if (keys[i].startsWith("tutorial_speech") && samples[i]!=0) guide=i;
        }
    }

    private void loadMusic(GameFolder folder,String track) {
        try (AssetFileDescriptor file=folder.audio("music",track)) {
            if (file==null) return;
            music=new MediaPlayer();
            music.setAudioAttributes(ATTRIBUTES);
            music.setDataSource(file);
            music.setLooping(true);
            music.prepare();
            music.setVolume(.45f,.45f);
            music.setOnErrorListener((player,what,extra) -> {
                Log.w(TAG,"Cannot play "+track+": "+what+"/"+extra);
                if (music==player) { music.release(); music=null; }
                return true;
            });
        } catch (IOException | IllegalArgumentException | SecurityException e) {
            if (music!=null) { music.release(); music=null; }
            Log.w(TAG,"Cannot load optional music "+track,e);
        }
    }

    private void loadEffect(GameFolder folder,String key,int index) {
        try (AssetFileDescriptor file=folder.audio("sound",key)) {
            if (file==null) return;
            if (file.getLength()<=0) throw new IOException("Sound has no readable length");
            if (effects==null) {
                effects=new SoundPool.Builder().setMaxStreams(8).setAudioAttributes(ATTRIBUTES).build();
                effects.setOnLoadCompleteListener((pool,id,status) -> {
                    if (status==0) loaded.set(id);
                    else Log.w(TAG,"Cannot decode sample "+id+": "+status);
                });
            }
            samples[index]=effects.load(file,1);
            if (samples[index]==0) throw new IOException("SoundPool rejected sample");
        } catch (IOException | IllegalArgumentException | SecurityException e) {
            Log.w(TAG,"Cannot load optional effect "+key,e);
        }
    }

    boolean available() { return music!=null || effects!=null; }
    boolean hasGuide() { return guide>=0; }
    boolean playingMusic() { return music!=null && music.isPlaying(); }

    void resume() {
        if (active || !available()) return;
        musicEnabled=music!=null && prefs.getBoolean(MUSIC,true);
        effectsEnabled=effects!=null && prefs.getBoolean(EFFECTS,true);
        guideEnabled=hasGuide() && prefs.getBoolean(GUIDE,false);
        if (!musicEnabled && !effectsEnabled && !guideEnabled) return;
        active=true;
        if (manager.requestAudioFocus(focus)==AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
            onFocus(AudioManager.AUDIOFOCUS_GAIN);
        else Log.i(TAG,"Audio focus unavailable; continuing without audio");
    }

    private void onFocus(int change) {
        if (!active) return;
        focused=change==AudioManager.AUDIOFOCUS_GAIN;
        if (focused && musicEnabled && music!=null) music.start();
        if (!focused) {
            if (playingMusic()) music.pause();
            if (effects!=null) effects.autoPause();
        }
    }

    boolean play(int cues) {
        if (!focused || effects==null) return false;
        boolean played=false;
        while (cues!=0) {
            int index=Integer.numberOfTrailingZeros(cues);
            cues&=cues-1;
            if (index==guide ? !guideEnabled : !effectsEnabled) continue;
            int id=samples[index];
            if (id==0 || !loaded.get(id)) continue;
            float volume=index==guide ? .3f : .85f;
            if (effects.play(id,volume,volume,1,0,1f)!=0) played=true;
            else Log.w(TAG,"Cannot play sample "+id);
        }
        return played;
    }

    void pause() {
        if (!active) return;
        onFocus(AudioManager.AUDIOFOCUS_LOSS);
        active=false;
        manager.abandonAudioFocusRequest(focus);
    }

    @Override public void close() {
        pause();
        if (music!=null) { music.release(); music=null; }
        if (effects!=null) { effects.release(); effects=null; }
    }
}
