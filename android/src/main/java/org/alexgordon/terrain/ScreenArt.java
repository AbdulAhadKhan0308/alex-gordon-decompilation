package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.util.Xml;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.function.IntConsumer;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

/** Read the selected folder's front-end layout once; only decode pictures for the current screen. */
final class ScreenArt {
    static final String HOME="mnMainMenu", ISLAND="mnShop", LOAD="mnLoadLevel", MAP="mnMapMenu", WIN="mnWin";
    static final String RESULTS="dlgLevelUp", BONUS_RESULTS="dlgBonusComplete";
    private static final String START="mnLoading";
    static final String[] PARTS={"home","land","ship","veran"};

    static final class Piece {
        final int x,y,w,h,cost;
        final String image,label;

        Piece(XmlPullParser xml) throws IOException {
            x=coordinate(xml,"_intX"); y=coordinate(xml,"_intY");
            w=coordinate(xml,"_intWidth"); h=coordinate(xml,"_intHeight");
            image=xml.getAttributeValue(null,"_keyImg");
            label=xml.getAttributeValue(null,"_keyText");
            String price=xml.getAttributeValue(null,"_iCost");
            try { cost=price==null ? 0 : Integer.parseInt(price); }
            catch (NumberFormatException e) { throw new IOException("Invalid price for "+image+": "+price,e); }
        }

        private static int coordinate(XmlPullParser xml,String key) throws IOException {
            String value=xml.getAttributeValue(null,key);
            try {
                int n=Integer.parseInt(value);
                if (n>=-4096 && n<=4096) return n;
            } catch (NumberFormatException e) { throw new IOException("Invalid layout "+key+": "+value,e); }
            throw new IOException("Out of range layout "+key+": "+value);
        }
    }

    static final class Upgrade {
        final String part;
        final int tier,cost;

        Upgrade(Book book,String part,int tier) throws IOException {
            this.part=part;
            this.tier=tier;
            String key="spr_"+ScreenArt.tier(part,tier);
            Map<String,Piece> shop=book.layouts.get(ISLAND);
            Piece piece=shop==null ? null : shop.get(key);
            if (tier<1 || tier>5 || piece==null || piece.cost<=0)
                throw new IOException("Invalid or missing island price: "+key);
            cost=piece.cost;
        }
    }

    static final class Book {
        private final Map<String,String> strings=new HashMap<>(), pictures=new HashMap<>();
        private final Map<String,Map<String,Piece>> layouts=new HashMap<>();

        Book(byte[] bytes) throws IOException {
            XmlPullParser xml=Xml.newPullParser();
            try {
                // This edition contains Windows-1252 bytes despite the encoding in the header.
                xml.setInput(new ByteArrayInputStream(bytes),"windows-1252");
                Map<String,Piece> layout=null;
                for (int tag=xml.next();tag!=XmlPullParser.END_DOCUMENT;tag=xml.next()) {
                    if (tag==XmlPullParser.END_TAG && ("MENU_MODULE".equals(xml.getName()) ||
                            "DLG_MODULE".equals(xml.getName()))) layout=null;
                    if (tag!=XmlPullParser.START_TAG) continue;
                    String name=xml.getName();
                    if ("STRING_MODULE".equals(name) || "IMAGE_MODULE".equals(name)) {
                        boolean text="STRING_MODULE".equals(name);
                        String value=xml.getAttributeValue(null,text ? "text" : "path");
                        String key=xml.nextText().trim();
                        if (value!=null) (text ? strings : pictures).put(key,value);
                    } else if ("MENU_MODULE".equals(name) || "DLG_MODULE".equals(name)) {
                        if (xml.next()!=XmlPullParser.TEXT) throw new IOException("Missing menu identifier");
                        String id=xml.getText().trim();
                        if (id.equals(HOME) || id.equals(LOAD) || id.equals(START) || id.equals(ISLAND) || id.equals(MAP) ||
                                id.equals(WIN) || id.equals(RESULTS) || id.equals(BONUS_RESULTS)) {
                            layout=new LinkedHashMap<>();
                            layouts.put(id,layout);
                        }
                    } else if (layout!=null && (name.equals("SPRITE_MODULE") || name.equals("BTN_MODULE") ||
                            name.equals("TEXT_MODULE"))) {
                        Piece piece=new Piece(xml);
                        layout.put(xml.nextText().trim(),piece);
                    }
                }
            } catch (XmlPullParserException e) {
                throw new IOException("Cannot read interface in Resources.xml",e);
            }
            GameFolder.mobileHints(strings);
        }

        String text(String id) throws IOException {
            String s=strings.get(id);
            if (s==null) throw new IOException("Missing text in Resources.xml: "+id);
            return s;
        }

        String image(String id) throws IOException {
            String path=pictures.get(id);
            if (path==null) throw new IOException("Missing image definition: "+id);
            return stem(path);
        }
    }

    static String stem(String path) throws IOException {
        String lower=path.trim().toLowerCase(Locale.ROOT).replace('\\','/');
        if (!lower.matches("data/[a-z0-9_-]+(/[a-z0-9_-]+)+\\.(gif|jpg|tga)"))
            throw new IOException("Invalid screen image path: "+path);
        return lower.substring(5,lower.length()-4);
    }

    final Map<String,Piece> layout;
    final Map<String,Bitmap> images=new HashMap<>();
    final Map<String,String> labels=new HashMap<>();
    final Map<String,Upgrade> offers=new HashMap<>();
    final BitmapFont font,small;
    final Book book;

    private ScreenArt(GameFolder folder,String menu) throws IOException {
        this(folder,menu,null);
    }

    private ScreenArt(GameFolder folder,String menu,IntConsumer progress) throws IOException {
        book=folder.book();
        layout=book.layouts.get(menu);
        if (layout==null) throw new IOException("Missing menu in Resources.xml: "+menu);
        font=folder.font("posterbodonibt");
        small=menu.equals(MAP) ? folder.font("stage_name") :
                menu.equals(ISLAND) || menu.equals(HOME) || menu.equals(RESULTS) || menu.equals(BONUS_RESULTS) ?
                folder.font("statistic-dark") : null;
        int n=0;
        for (Map.Entry<String,Piece> entry:layout.entrySet()) {
            if (progress!=null) progress.accept(n++*95/layout.size());
            Piece p=entry.getValue();
            if (p.label!=null && !p.label.isEmpty()) labels.put(entry.getKey(),book.text(p.label));
            if (p.image==null || p.image.isEmpty() || p.image.equals("bonus_glow")) continue;
            if (menu.equals(LOAD) && p.image.startsWith("loading")) continue;
            if (menu.equals(MAP) && entry.getKey().equals("btnPlay")) continue;
            if (menu.equals(ISLAND) && (entry.getKey().matches("spr_(home|land|veran|ship)0[1-5]") ||
                    entry.getKey().startsWith("spr_icon_"))) continue;
            add(folder,p.image);
        }
        if (menu.equals(ISLAND) || menu.equals(MAP) || menu.equals(HOME)) {
            add(folder,"dialog_small");
            add(folder,"button_small");
            for (String id:new String[]{"ok","yes","no"}) labels.put(id,book.text(id));
        }
    }

    private void add(GameFolder folder,String key) throws IOException {
        if (!images.containsKey(key)) images.put(key,folder.picture(book.image(key)));
    }

    private void panel(GameFolder folder) throws IOException {
        add(folder,"dialog_big");
        add(folder,"button_small");
        add(folder,"checkbox");
    }

    void require(String... ids) throws IOException {
        for (String id:ids) if (!layout.containsKey(id)) throw new IOException("Missing screen item: "+id);
    }

    static ScreenArt startup(GameFolder folder) throws IOException {
        ScreenArt art=new ScreenArt(folder,START);
        art.require("sprBack","loadingBar","txtLoading");
        art.images.put("ambient",Bitmap.createScaledBitmap(art.images.get("loading_back"),20,15,true));
        return art;
    }

    static ScreenArt home(GameFolder folder,IntConsumer progress) throws IOException {
        ScreenArt art=new ScreenArt(folder,HOME,progress);
        art.require("btnStart","btnOptions","btnScore","btnShop","btnExit","btnWelcome","welcome","hero_body","hero_eyes");
        art.panel(folder);
        art.add(folder,"big_button");
        art.labels.put("greeting",art.book.text("welcome"));
        art.labels.put("quit",art.book.text("quit_game?"));
        return art;
    }

    static ScreenArt results(GameFolder folder,boolean bonus) throws IOException {
        ScreenArt art=new ScreenArt(folder,bonus ? BONUS_RESULTS : RESULTS);
        art.panel(folder);
        art.require("back","btnNextLevel","btnMenu","btnReplay","sprScoreIcon","sprTimeIcon","sprKillIcon",
                "txtScores","txtTime","txtMonsters","txtStars","txtScoresVal","txtTimeVal","txtMonstersVal","txtStarsVal");
        if (bonus) art.add(folder,"stats-star");
        else art.require("sprSecretsIcon","sprStarsIcon","txtSecrets","txtSecretsVal");
        return art;
    }

    static ScreenArt victory(GameFolder folder) throws IOException {
        ScreenArt art=new ScreenArt(folder,WIN);
        art.require("sprName3","sprName","sprName1","sprName2");
        return art;
    }

    static final class Loading {
        final ScreenArt art;
        final BitmapFont font;
        final List<String> lines;
        final String stage;

        Loading(GameFolder folder,String stage) throws IOException {
            this.stage=stage;
            art=new ScreenArt(folder,LOAD);
            art.require("sprBar","sprHamster");
            String theme="loading"+stage.substring(0,stage.indexOf('-'));
            art.images.put("back",folder.picture(art.book.image(theme)));
            art.add(folder,"tutwindow");
            GameFolder.Stop stop=folder.route().stops.get(stage);
            String key=stop==null || stop.hint.isEmpty() ? "tu_jump" : stop.hint;
            if (folder.has("tutorial/"+key+".jpg"))
                art.images.put("tip",folder.picture("tutorial/"+key));
            font=folder.font("menu");
            lines=font.wrap(art.book.text(key),art.images.containsKey("tip") ? 430 : 545);
            art.labels.put("wait",art.book.text("loading"));
        }
    }

    static String tier(String part,int n) { return part+"0"+n; }

    private void offers(PlaySave save) throws IOException {
        for (String part:PARTS) {
            int level=save.upgrade(part);
            if (level<5) offers.put(part,new Upgrade(book,part,level+1));
        }
    }

    static ScreenArt island(GameFolder folder,PlaySave save) throws IOException {
        ScreenArt art=new ScreenArt(folder,ISLAND);
        art.require("back","spr_land_back","spr_plate","spr_palm","button_next","button_menu","spr_scores");
        art.add(folder,"shop_gray");
        art.add(folder,"shop_red");
        art.offers(save);
        for (String part:PARTS) {
            int level=save.upgrade(part);
            if (level>0) {
                String key=tier(part,level);
                art.require("spr_"+key);
                art.add(folder,key);
            }
            art.require("spr_btn_"+part,"spr_icon_"+part);
            art.add(folder,"small_"+tier(part,Math.min(5,level+1)));
        }
        art.labels.put("help",art.book.text("tu_shop"));
        return art;
    }

    static ScreenArt map(GameFolder folder,PlaySave player) throws IOException {
        ScreenArt art=new ScreenArt(folder,MAP);
        art.require("top","bottom","btnMenu","btnPlay","btnTrophy","btnPrev","btnNext");
        for (String key:new String[]{"map00","map01","map02","point_enable","point_disable","dot",
                "point_bonus1","point_bonus2","empty_star","full_star","flag_small","flag_stock"})
            art.images.put(key,folder.picture("design0/"+key));
        art.images.put("traveler",folder.picture("objects/hero/normal/idle1"));
        art.images.put("running",folder.picture("objects/hero/normal/run"));
        art.add(folder,"superstar");
        art.add(folder,"dialog_big");
        art.add(folder,"big_button");
        for (String id:new String[]{"stage","level","map_not_available","txtBuyNotStar","txtBuyLevelMsg0","txtBuyLevelMsg1"})
            art.labels.put(id,art.book.text(id));
        art.offers(player);
        for (GameFolder.Stop stop:folder.route().stops.values()) art.labels.put(stop.id,art.book.text("map"+stop.id));
        return art;
    }
}
