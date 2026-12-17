package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import java.io.BufferedReader;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class PairReference {
    static final String ALPHA = "74ec8823477750c999bb2aa750b59861c74557366c5efce819515ed8e9215e7c";

    static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    static void checkAlpha(int[] pixels) throws Exception {
        require(pixels.length == 128*48, "Wrong crop size");
        checkAlpha(pixels,ALPHA);
    }

    private static void checkAlpha(int[] pixels, String expected) throws Exception {
        MessageDigest hash = MessageDigest.getInstance("SHA-256");
        for (int pixel : pixels) hash.update((byte)(pixel >>> 24));
        StringBuilder hex = new StringBuilder();
        for (byte b : hash.digest()) hex.append(String.format(Locale.ROOT,"%02x", b & 255));
        require(expected.contentEquals(hex), "Alpha plane differs: " + hex);
    }

    static int[] check(NativeLevel level) throws Exception {
        require(Arrays.equals(level.bounds(),new int[]{-6400,-1248,12864,1584}), "Unexpected world bounds");
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-33}), "Unexpected standing position");
        int[] alex = level.render(-5869,-172,66,80);
        checkAlpha(alex,"24f3e8d1ad65d9848cd742c0f6aa2a4b2acfb0146abcb2263deb688bd43912da");
        int sample = alex[5*66+33];
        require(Math.abs(((sample>>>16)&255)-101)<=4 && Math.abs(((sample>>>8)&255)-46)<=4 &&
                Math.abs((sample&255)-25)<=4,"Wrong stand frame or colors");
        int[] pair = level.render(-1408,-48,128,48);
        checkAlpha(pair);
        // Compare both seam pixels and the center of each tile. Leave room for JPEG codec rounding.
        int[] xs = {32,63,64,96};
        int[] reference = {0xceb3c8,0x9f8988,0xac919d,0xcdb3ca};
        for (int i=0; i<xs.length; i++) {
            int pixel = pair[24*128 + xs[i]];
            for (int shift=0; shift<=16; shift+=8)
                require(Math.abs(((pixel>>>shift)&255)-((reference[i]>>>shift)&255))<=4,
                        "Color or alignment differs at x=" + xs[i]);
        }
        int[] right = level.render(-1344,-48,64,48);
        for (int y=0; y<48; y++) for (int x=0; x<64; x++)
            require(right[y*64+x]==pair[y*128+x+64], "Right tile moved when viewport changed");
        return pair;
    }

    static NativeLevel.Progress checkStages(GameFolder folder,PlaySave save) throws Exception {
        List<String> stages=folder.stages();
        String second=folder.next("1-1",stages);
        require("1-2".equals(second),"Supply both map1-1 and map1-2 MAP/WRF pairs to test progression");
        NativeLevel.Progress cleared;
        try (NativeLevel level=folder.load("1-1",true,null)) {
            PlayHud hud=folder.loadHud("1-1",level);
            checkPlay(level,hud);
            cleared=firstCourse(level,hud,save);
        }
        try (NativeLevel level=folder.load(second,true,cleared)) {
            require(level.progress().score==cleared.score && level.progress().lives==cleared.lives &&
                    level.progress().checkpoint==0 && level.progress().starMask==0 && level.progress().coins==0 &&
                    level.progress().totalCoins==270,"Expected carried money/lives and a fresh second level");
            try {
                save.restore("1-1",level);
                throw new AssertionError("Restored a first-stage save onto a different map");
            } catch (java.io.IOException expected) {
                require(expected.getMessage().contains("Map has changed"),"Unexpected save error: "+expected);
            }
            secondCourse(level);
            cleared=level.progress();
        }
        String third=folder.next(second,stages);
        if (third!=null) {
            require("1-3".equals(third),"Unexpected campaign order after 1-2");
            try (NativeLevel level=folder.load(third,true,cleared)) {
                thirdCourse(level);
                cleared=level.progress();
            }
        }
        return cleared;
    }

    // Each token is a tick count and optional direction, jump edge and held boost, e.g. 35RJ or 160RDB.
    static String checkRemaining(GameFolder folder,PlaySave save,NativeLevel.Progress carry,InputStream controls)
            throws Exception {
        int campaign=3, challenges=0;
        try (BufferedReader reader=new BufferedReader(new InputStreamReader(controls,StandardCharsets.US_ASCII))) {
            List<String> stages=folder.stages();
            require(stages.size()==50 && stages.contains("1-3"),"Full replay requires all 50 MAP/WRF pairs");
            Set<String> pending=new HashSet<>(stages);
            pending.removeAll(Arrays.asList("1-1","1-2","1-3"));
            String next=folder.next("1-3",stages);
            for (String line; (line=reader.readLine())!=null;) {
                String[] run=line.split(" ");
                String id=run[0];
                require(pending.remove(id),"Unexpected or duplicate replay: "+id);
                boolean main=next!=null;
                require(!main || id.equals(next),"Expected next stage "+next+", got "+id);
                try (NativeLevel level=folder.load(id,true,main ? carry : null)) {
                    NativeLevel.Progress start=level.progress();
                    require(start.score==(main ? carry.score : 0) && start.lives==(main ? carry.lives : 3) &&
                            start.outcome==NativeLevel.PLAYING && start.checkpoint==0,"Wrong inventory at "+id);
                    PlayHud hud=folder.loadHud(id,level);
                    if (id.equals("1-9")) {
                        run(level,0,8999,false);
                        require(level.progress().outcome==NativeLevel.PLAYING,"Treasure timer expired early");
                        run(level,0,1,false);
                        require(level.progress().outcome==NativeLevel.FAILED,"Missing timed failure");
                        save.write(id,level);
                        save.restore(id,level);
                        require(level.progress().seconds==0 && level.progress().outcome==NativeLevel.PLAYING,
                                "Reloading a failed challenge must allow a fresh attempt");
                    }
                    if (id.equals("3-6")) {
                        run(level,1,216,false);
                        NativeLevel.Progress active=level.progress();
                        require(active.bonusSeconds(1)==10 && (hudPixels(hud,active)[74*800+56]>>>24)>0,
                                "Missing sleep bonus plate or countdown");
                        save.write(id,level);
                        level.restart();
                        save.restore(id,level);
                        require(level.progress().bonusSeconds(1)==10,"Lost sleep bonus on resume");
                        run(level,0,1000,false);
                        require(level.progress().bonusSeconds(1)==0,"Sleep timer did not expire");
                        level.restart();
                    }
                    replay(level,hud,run);
                    NativeLevel.Progress done=level.progress();
                    require(done.outcome==NativeLevel.COMPLETE,id+" did not clear: "+Arrays.toString(level.playerAnchor())+
                            ", outcome "+done.outcome+", "+done.treasure+"/"+done.required+", "+done.seconds+" s");
                    if (done.required>0) {
                        ++challenges;
                        require(done.limit>0 && done.seconds<=done.limit && done.treasure>=done.required &&
                                done.secrets==done.totalSecrets,"Incomplete collection objective at "+id);
                    }
                    renderPlay(level);
                    save.write(id,level);
                    level.restart();
                    save.restore(id,level);
                    NativeLevel.Progress restored=level.progress();
                    require(restored.outcome==NativeLevel.COMPLETE && restored.score==done.score &&
                            restored.lives==done.lives && restored.seconds==done.seconds &&
                            restored.treasure==done.treasure && restored.secrets==done.secrets &&
                            restored.defeated==done.defeated && restored.secretTicks==0,
                            "Completion did not survive reload at "+id);
                    hudPixels(hud,restored);
                    if (main) {
                        carry=restored;
                        ++campaign;
                        next=folder.next(id,stages);
                        if (next==null) require(id.equals("5-10"),"Campaign ended at "+id);
                    } else require(folder.next(id,stages)==null,"Bonus linked into campaign: "+id);
                } catch (java.io.IOException e) {
                    throw new java.io.IOException("Playing "+id+": "+e.getMessage(),e);
                }
            }
            require(pending.isEmpty(),"Missing replays: "+pending);
        }
        require(campaign==35 && challenges==10,"Unexpected campaign or challenge count: "+campaign+", "+challenges);
        try (NativeLevel level=folder.load("5-10",true,null)) {
            require(!"5-10".equals(save.stage()) && save.has("5-10"),"Bonus replaced the campaign slot");
            save.restore("5-10",level);
            NativeLevel.Progress finale=level.progress();
            require(finale.outcome==NativeLevel.COMPLETE && finale.score==carry.score && finale.lives==carry.lives,
                    "Bonus changed the saved campaign result");
        }
        return "50 clears: "+campaign+" campaign, 15 bonus ("+challenges+" collection); final campaign score "+
                carry.score+", lives "+carry.lives;
    }

    static void replay(NativeLevel level,PlayHud hud,String[] run) throws Exception {
        String id=run[0];
        Pattern input=Pattern.compile("([1-9][0-9]{0,3})[LR]?[UD]?J?B?");
        boolean sawSecret=false;
        for (int i=1;i<run.length;i++) {
            String token=run[i];
            Matcher m=input.matcher(token);
            require(m.matches(),"Invalid controls at "+id+": "+token);
            move(level,Integer.parseInt(m.group(1)),token.contains("R") ? 1 : token.contains("L") ? -1 : 0,
                    token.contains("D") ? 1 : token.contains("U") ? -1 : 0,token.contains("J"),token.contains("B"));
            if (id.equals("1-9") && !sawSecret && level.progress().secrets>0) {
                NativeLevel.Progress notice=level.progress();
                require(notice.secretTicks>0 && gold(hudPixels(hud,notice),110,690,145,280)>500,
                        "First secret missing its announcement");
                sawSecret=true;
            }
        }
        if (id.equals("1-9")) require(sawSecret && level.progress().secrets==8,"Missing secret rooms");
    }

    // These runs use the same input batches as the live surface, from a fresh spawn to the actual banner.
    private static void move(NativeLevel level,int ticks,int x,int y,boolean jump,boolean boost) throws Exception {
        while (ticks>0) {
            int batch=Math.min(12,ticks);
            level.advance(batch,x,y,jump,boost);
            jump=false;
            ticks-=batch;
        }
    }

    private static void run(NativeLevel level,int x,int ticks,boolean jump) throws Exception {
        move(level,ticks,x,0,jump,false);
    }

    private static void renderPlay(NativeLevel level) throws Exception {
        int[] origin=level.cameraView(412,540);
        int[] frame=new int[412*540];
        level.renderInto(origin[0],origin[1],412,540,false,frame);
        require(Arrays.equals(frame,level.render(origin[0],origin[1],412,540)),"Play frame buffers differ");
    }

    private static NativeLevel.Progress firstCourse(NativeLevel level,PlayHud hud,PlaySave save) throws Exception {
        run(level,1,120,false);
        for (int ticks:new int[]{119,98,95,204,140,140,120,108,132,120,95,140}) run(level,1,ticks,true);
        run(level,0,50,false);
        run(level,-1,100,false);
        run(level,0,90,false);
        run(level,1,335,false);
        NativeLevel.Progress wet=level.progress();
        require(wet.swimming() && wet.airPermille<1000,"First dive did not start the oxygen clock");
        save.write("1-1",level);
        move(level,90,1,1,false,false);
        move(level,135,1,0,false,true);
        require(level.progress().airPermille<wet.airPermille-100,"Boost did not consume extra air");
        int[] gauge=hudPixels(hud,level.progress());
        checkHudColor(gauge[583*800+342],25,198,228,"Oxygen fill");
        require((gauge[583*800+635]&255)<100,"Oxygen fill did not recede");
        renderPlay(level);
        move(level,85,0,-1,false,false);
        require(level.progress().airPermille==1000,"Surfacing did not refill air");
        run(level,1,95,true);
        require(!level.progress().swimming() && level.playerAnchor()[0]>384,"Cannot jump out of the first basin");
        run(level,1,120,true);
        run(level,1,725,false);
        run(level,1,130,true);
        run(level,1,220,false);
        require(level.progress().checkpoint==3 && level.progress().swimming(),"Missed the last checkpoint or second pool");
        move(level,160,1,1,false,true);
        move(level,225,1,0,false,true);
        move(level,95,0,-1,false,false);
        run(level,1,830,true);
        NativeLevel.Progress done=level.progress();
        require(done.outcome==NativeLevel.COMPLETE && done.lives==3,
                "First course did not clear: "+Arrays.toString(level.playerAnchor()));
        renderPlay(level);
        int[] banner=hudPixels(hud,done);
        require(gold(banner,68,732,261,302)>4000 && gold(banner,180,620,309,330)>150,
                "Completion banner missing or misplaced");
        int[] finished=level.snapshot();
        save.restore("1-1",level);
        NativeLevel.Progress resumed=level.progress();
        require(resumed.checkpoint==1 && !resumed.swimming() && resumed.coins==wet.coins &&
                resumed.score==wet.score && resumed.lives==wet.lives && resumed.health==wet.health &&
                level.playerAnchor()[0]==-1960,"Resume must return to Lucky with earned inventory, not underwater");
        level.restore(finished);
        save.write("1-1",level);
        level.restart();
        save.restore("1-1",level);
        require(level.progress().outcome==NativeLevel.COMPLETE && level.progress().score==done.score,
                "Completion must survive a reload");
        return done;
    }

    private static void secondCourse(NativeLevel level) throws Exception {
        run(level,-1,241,false);
        require(level.progress().grip>=0,"Missed the first hanging rope");
        move(level,240,0,1,false,false);
        run(level,1,300,false);
        run(level,1,190,true);
        run(level,0,105,false);
        run(level,-1,100,false);
        run(level,-1,120,true);
        run(level,1,115,false);
        run(level,-1,75,false);
        run(level,0,65,false);
        run(level,1,552,false);
        run(level,1,265,true);
        require(level.progress().checkpoint==2,"Missed lower checkpoint");
        run(level,1,40,true);
        run(level,0,60,false);
        run(level,0,100,true);
        run(level,-1,60,true);
        run(level,0,45,false);
        run(level,0,100,true);
        run(level,0,60,true);
        move(level,250,0,-1,false,false);
        require(level.progress().grip>=0 && level.playerAnchor()[1]<-1400,"Could not climb the shaft");
        run(level,1,743,true);
        require(level.progress().grip>=0 && level.playerAnchor()[0]>650,"Could not cross the horizontal rope");
        renderPlay(level);
        run(level,1,197,true);
        run(level,1,459,true);
        require(level.progress().grip>=0 && level.playerAnchor()[0]>2100,"Could not ride the diagonal rope");
        run(level,1,205,true);
        run(level,1,122,true);
        run(level,1,565,true);
        move(level,105,1,1,false,false);
        run(level,1,100,false);
        move(level,160,0,1,false,false);
        run(level,-1,35,false);
        run(level,-1,1065,true);
        NativeLevel.Progress done=level.progress();
        require(done.outcome==NativeLevel.COMPLETE && done.checkpoint==3 && done.lives==4,
                "Second course did not clear with the extra life: "+Arrays.toString(level.playerAnchor()));
        renderPlay(level);
    }

    private static void thirdCourse(NativeLevel level) throws Exception {
        run(level,1,258,false);
        run(level,-1,372,false);
        move(level,480,1,0,false,true);
        move(level,65,1,-1,false,false);
        run(level,1,430,true);
        move(level,535,1,0,false,true);
        move(level,45,0,-1,false,false);
        run(level,0,100,true);
        run(level,0,100,true);
        run(level,1,180,true);
        run(level,1,78,true);
        run(level,0,35,false);
        require(level.playerAnchor()[1]<-750,"Trampoline did not lift Alex over the central wall");
        renderPlay(level);
        run(level,1,130,false);
        run(level,1,43,true);
        run(level,1,402,true);
        move(level,55,0,-1,false,false);
        run(level,1,270,true);
        move(level,405,1,0,false,true);
        move(level,65,1,-1,false,false);
        for (int ticks:new int[]{44,124,44,270}) run(level,1,ticks,true);
        move(level,305,1,0,false,true);
        move(level,65,1,-1,false,false);
        for (int ticks:new int[]{43,104,380,45,103,48,829}) run(level,1,ticks,true);
        NativeLevel.Progress done=level.progress();
        require(done.outcome==NativeLevel.COMPLETE && done.checkpoint==5 && done.starCount()>0,
                "Third course did not clear with the underwater star: "+Arrays.toString(level.playerAnchor()));
        renderPlay(level);
    }

    private static void checkPlay(NativeLevel level, PlayHud hud) throws Exception {
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-33}),"Unexpected play spawn");
        int[] wide=level.cameraView(1199,553);
        int[] sampled=new int[600*277];
        level.renderInto(wide[0],wide[1],1199,553,true,sampled);
        int[] full=level.render(wide[0],wide[1],1199,553);
        for (int y=0;y<553;y+=2) for (int x=0;x<1199;x+=2)
            require(sampled[(y/2)*600+x/2]==full[y*1199+x],"Reduced detail changed the visible world");
        require(Arrays.equals(level.cameraView(412,540),new int[]{-5831-206,-98-270}),
                "Camera must start on the body centre: "+Arrays.toString(level.cameraView(412,540)));
        NativeLevel.Progress initial=level.progress();
        require(initial.checkpoint==0 && initial.score==0 && initial.coins==0 && initial.totalCoins==177 &&
                initial.starCount()==0 && initial.starSlots==7 && initial.lives==3 && initial.health==4,
                "Wrong fresh level-one HUD inventory");
        int[] initialHud=hudPixels(hud,initial);
        checkHudColor(initialHud[17*800+24],221,200,152,"Money bag");
        checkHudColor(initialHud[21*800+384],218,118,33,"Star plate");
        checkHudColor(initialHud[12*800+108],239,212,88,"Sixth money digit at zero");
        checkHudColor(initialHud[12*800+427],239,212,88,"Right-aligned zero stars");
        require((initialHud[30*800+45]>>>24)==128,"Money plate lost its half-transparent mask");
        require(initialHud[20*800+250]==0,"HUD should leave the world visible between the plates");
        checkHudColor(initialHud[19*800+727],87,47,7,"Centred MENU label");
        checkHudColor(initialHud[570*800+140],215,0,1,"First heart");
        checkHudColor(initialHud[570*800+191],215,0,1,"Fourth heart");
        require(((initialHud[570*800+208]>>>8)&255)>150,"A fresh level shows four hearts, not five");
        int[] scene=level.render(-5831-206,-88-270,412,540);
        int covered=0, blue=0;
        for (int px : scene) {
            if ((px>>>24)>=250) covered++;
            if ((px&255)>((px>>>16)&255)+60) blue++;
        }
        require(covered==scene.length && blue>scene.length/20,
                "Play view at spawn lacks the sky and sea backdrop: "+covered+" covered, "+blue+" blue");
        checkLuckyPixel(level,252,222,160); // First frame of the sleeping sheet.
        level.advance(6,1,true);
        level.respawn();
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-57}),"Respawn before a checkpoint must use the MAP start");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        checkLanding(level,-5831,-33);
        int[] before=level.render(-5285,-224,64,64);
        for (int i=0;i<10;i++) level.advance(12,1,false);
        require(Math.abs(level.playerAnchor()[0]+5474.39f)<0.02f,"Incorrect run speed");
        level.advance(1,1,true);
        for (int i=0;i<3;i++) level.advance(12,1,false);
        require(level.playerAnchor()[1]<-210,"Jump did not lift Alex above the first platform");
        require(level.advance(12,1,false)==0,"Coin awarded before contact");
        require(level.advance(12,1,false)==10 && level.progress().coins==1,"First small coin not counted");
        int coin=Arrays.asList(NativeLevel.soundKeys()).indexOf("bonus_coin_sm");
        require(coin>=0 && (level.progress().sounds&(1<<coin))!=0,"Lost coin sound within a batch");
        int[] firstCoinHud=hudPixels(hud,level.progress());
        checkHudColor(firstCoinHud[12*800+108],87,47,7,"Ten points, not one coin, in the money display");
        checkHudColor(firstCoinHud[15*800+121],87,47,7,"Final zero in 0000010");
        require(level.advance(12,1,false)==10,"First coin awarded twice");
        require((level.progress().sounds&(1<<coin))==0,"Repeated pickup sound without a new coin");
        int score=level.advance(12,1,false);
        require(level.playerAnchor()[1]==-150 && score==20 && level.progress().coins==2,"Platform landing/second coin failed: "+score);
        int probe=32*64+16;
        int[] after=level.render(-5285,-224,64,64);
        require((before[probe]>>>24)==255 && after[probe]!=before[probe] && (after[probe]>>>24)>=250,
                "Expected the collected coin to reveal the scenery behind it");
        for (int i=0;i<5;i++) require(level.advance(12,0,false)==20,"Coin awarded more than once");

        level.respawn();
        require(level.advance(0,0,false)==20 && level.progress().coins==2,"Retry rolled back coins or score");
        require(level.render(-5285,-224,64,64)[probe]==after[probe],"Retry resurrected a collected coin");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        // Take the upper route from the start. No position overrides: the ordinary jump
        // input must carry Alex through Lucky's trigger while he is still in the air.
        // Land on the first turtle and allow for its rebound.
        int tick=0;
        for (int launch : new int[]{120,239,337,432,636,776,916,1036,1144,1276}) {
            while (tick<launch) {
                int n=Math.min(12,launch-tick);
                level.advance(n,1,false);
                tick+=n;
            }
            level.advance(1,1,true);
            ++tick;
        }
        while (level.progress().checkpoint==0 && tick<1340) { level.advance(1,1,false); ++tick; }
        require(level.progress().checkpoint==1 && level.playerAnchor()[1]<-513,"Airborne contact did not wake Lucky 1");
        NativeLevel.Progress stomp=level.progress();
        require(stomp.totalEnemies==5 && stomp.defeated==1,
                "The first stomp should count once: "+stomp.defeated+"/"+stomp.totalEnemies);
        int points=level.advance(11,0,false);
        checkLuckyPixel(level,13,0,0); // Third frame of wake_up; hero is still left of this pixel.
        level.respawn();
        require(Arrays.equals(level.playerAnchor(),new float[]{-1960,-560}),"Retry did not restore Lucky's MAP anchor");
        require(level.advance(0,0,false)==points && level.progress().checkpoint==1,"Checkpoint or score lost on retry");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        checkLanding(level,-1960,-513);

        // Hop over the second turtle (patrolling x -1655..-1555) untouched, then jump to the shelf carrying star slot 1.
        for (int n=44;n>0;n-=12) level.advance(Math.min(n,12),1,false);
        level.advance(1,1,true);
        for (int n=120;n>0;n-=12) level.advance(Math.min(n,12),1,false);
        level.advance(1,1,true);
        for (int i=0;i<33 && level.progress().starMask==0;i++) level.advance(12,1,false);
        NativeLevel.Progress star=level.progress();
        require(star.starMask==2 && star.starCount()==1 && star.starSlots==7,
                "The leftmost pickup must record slot 1 but display one star: "+Arrays.toString(level.playerAnchor()));
        int[] oneStarHud=hudPixels(hud,star);
        checkHudColor(oneStarHud[12*800+427],87,47,7,"Right-aligned one star, not its slot bitmask");
        level.respawn();
        NativeLevel.Progress retry=level.progress();
        require(retry.starMask==star.starMask && retry.coins==star.coins && retry.score==star.score,
                "Respawn reset the level collection");

        // Running right from Lucky 1 crosses the second turtle's whole patrol (x -1655..-1555) on the ground.
        for (int i=0;i<3;i++) level.advance(12,0,false);
        int ran=0;
        while (level.progress().health==4 && ran<400) { level.advance(4,1,false); ran+=4; }
        NativeLevel.Progress bitten=level.progress();
        require(bitten.health==3 && bitten.lives==3 && bitten.outcome==NativeLevel.PLAYING,
                "A turtle's side must cost exactly one heart: "+bitten.health+" after "+ran+" ticks");
        float hitX=level.playerAnchor()[0];
        require(hitX>-1760 && hitX<-1500,"Turtle contact happened away from its patrol: "+hitX);
        for (int i=0;i<4;i++) level.advance(12,1,false);
        require(level.progress().health==3,"Blinking invulnerability must ignore repeated contact");
        int[] door=level.render(5696-112,-600,800,600);
        require(door.length==800*600,"Exit door view failed to render");

        level.restart();
        NativeLevel.Progress fresh=level.progress();
        require(fresh.score==0 && fresh.coins==0 && fresh.starMask==0 && fresh.checkpoint==0 && fresh.lives==3 &&
                fresh.health==4 && fresh.outcome==NativeLevel.PLAYING,"Restart must restore the fresh level");
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-33}),"Restart must return Alex to the start");

        require(gold(hudPixels(hud,fresh),68,732,261,302)==0,"Restart left the banner visible");
    }

    private static int gold(int[] hud,int x0,int x1,int y0,int y1) {
        int n=0;
        for (int y=y0;y<=y1;y++) for (int x=x0;x<x1;x++) {
            int px=hud[y*800+x], r=(px>>>16)&255, g=(px>>>8)&255, b=px&255;
            if ((px>>>24)>200 && r>200 && g>110 && g<220 && b<110) n++;
        }
        return n;
    }

    private static int[] hudPixels(PlayHud hud,NativeLevel.Progress progress) {
        Bitmap bmp=Bitmap.createBitmap(800,600,Bitmap.Config.ARGB_8888);
        try {
            hud.draw(new Canvas(bmp),800,600,progress);
            int[] pixels=new int[800*600];
            bmp.getPixels(pixels,0,800,0,0,800,600);
            return pixels;
        } finally { bmp.recycle(); }
    }

    private static void checkHudColor(int px,int r,int g,int b,String feature) {
        require((px>>>24)==255 && Math.abs(((px>>>16)&255)-r)<=4 && Math.abs(((px>>>8)&255)-g)<=4 &&
                Math.abs((px&255)-b)<=4,feature+" HUD art or anchor differs: "+Integer.toHexString(px));
    }

    private static void checkLuckyPixel(NativeLevel level,int r,int g,int b) throws Exception {
        int px=level.render(-1967,-588,1,1)[0];
        require((px>>>24)==255 && Math.abs(((px>>>16)&255)-r)<=4 && Math.abs(((px>>>8)&255)-g)<=4 &&
                Math.abs((px&255)-b)<=4,"Unexpected Lucky sheet, offset or frame: "+Integer.toHexString(px));
    }

    private static void checkLanding(NativeLevel level,int x,int y) throws Exception {
        float[] p=level.playerAnchor();
        require(p[0]==x && Math.abs(p[1]-y)<0.001f,"Wrong landing after respawn: "+Arrays.toString(p));
    }
}
