package org.alexgordon.terrain;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** A SexyApp ImageFont: a glyph atlas plus a descriptor of rects, advances, offsets and kerning. */
final class BitmapFont {
    private static final class Glyph { Rect src; int advance, dx, dy; }
    private final Bitmap atlas;
    private final Map<Character,Glyph> glyphs=new HashMap<>();
    private final Map<String,Integer> kerning=new HashMap<>();
    private final Rect dest=new Rect();
    final int ascent;

    BitmapFont(byte[] descriptor, Bitmap atlas) throws IOException {
        this.atlas=atlas;
        Map<String,Object> defines=new HashMap<>();
        Parser p=new Parser(new String(descriptor,StandardCharsets.ISO_8859_1));
        int asc=-1;
        while (p.more()) {
            String command=p.word();
            if (command.equals("Define")) { String name=p.word(); defines.put(name,p.value()); p.expect(';'); continue; }
            List<Object> args=new ArrayList<>();
            while (!p.peek(';')) args.add(p.value());
            p.expect(';');
            for (int i=0;i<args.size();i++)
                if (args.get(i) instanceof String && defines.containsKey(args.get(i))) args.set(i,defines.get(args.get(i)));
            switch (command) {
                case "LayerSetAscent": asc=number(args.get(1)); break;
                case "LayerSetImageMap":
                    zip(args,(c,v) -> glyph(c).src=rect(v));
                    break;
                case "LayerSetCharWidths": zip(args,(c,v) -> glyph(c).advance=number(v)); break;
                case "LayerSetCharOffsets":
                    zip(args,(c,v) -> { List<?> xy=(List<?>)v; glyph(c).dx=number(xy.get(0)); glyph(c).dy=number(xy.get(1)); });
                    break;
                case "LayerSetKerningPairs": {
                    List<?> pairs=list(args.get(1)), values=list(args.get(2));
                    if (pairs.size()!=values.size()) throw new IOException("Font kerning lists differ in length");
                    for (int i=0;i<pairs.size();i++) kerning.putIfAbsent((String)pairs.get(i),number(values.get(i)));
                    break;
                }
                default: break;
            }
        }
        if (asc<0 || glyphs.isEmpty()) throw new IOException("Font descriptor has no ascent or glyphs");
        for (Glyph g : glyphs.values())
            if (g.src!=null && (g.src.left<0 || g.src.top<0 || g.src.right>atlas.getWidth() || g.src.bottom>atlas.getHeight()))
                throw new IOException("Font glyph outside its atlas");
        ascent=asc;
    }

    private interface Entry { void set(char c,Object v) throws IOException; }
    private Glyph glyph(char c) { return glyphs.computeIfAbsent(c,k -> new Glyph()); }
    private static int number(Object o) throws IOException {
        if (!(o instanceof Integer)) throw new IOException("Font descriptor expected a number");
        return (Integer)o;
    }
    private static List<?> list(Object o) throws IOException {
        if (!(o instanceof List)) throw new IOException("Font descriptor expected a list");
        return (List<?>)o;
    }
    private static Rect rect(Object o) throws IOException {
        List<?> r=list(o);
        int x=number(r.get(0)), y=number(r.get(1));
        return new Rect(x,y,x+number(r.get(2)),y+number(r.get(3)));
    }
    // The first definition of a character wins; later duplicates in the list are mis-encoded symbols.
    private void zip(List<Object> args, Entry entry) throws IOException {
        List<?> chars=list(args.get(1)), values=list(args.get(2));
        if (chars.size()!=values.size()) throw new IOException("Font lists differ in length");
        java.util.Set<Character> seen=new java.util.HashSet<>();
        for (int i=0;i<chars.size();i++) {
            String s=(String)chars.get(i);
            if (s.length()!=1) throw new IOException("Font character list holds a string");
            if (seen.add(s.charAt(0))) entry.set(s.charAt(0),values.get(i));
        }
    }

    /** Width in pixels, including kerning, as SexyApp's StringWidth. */
    int width(String text) {
        int x=0;
        for (int i=0;i<text.length();i++) x+=step(text,i);
        return x;
    }

    List<String> wrap(String text,int width) {
        List<String> block=new ArrayList<>();
        String line="";
        for (String word:text.trim().split("\\s+")) {
            String next=line.isEmpty() ? word : line+" "+word;
            if (!line.isEmpty() && width(next)>width) {
                block.add(line);
                line=word;
            } else line=next;
        }
        block.add(line);
        return block;
    }

    private int step(String text,int i) {
        Glyph g=glyphs.get(text.charAt(i));
        int k=i>0 ? kerning.getOrDefault(""+text.charAt(i-1)+text.charAt(i),0) : 0;
        return k+(g==null ? 0 : g.advance);
    }

    /** Draws text with its baseline at y and its left edge at x. */
    void draw(Canvas canvas,Paint paint,String text,int x,int baseline) {
        for (int i=0;i<text.length();i++) {
            Glyph g=glyphs.get(text.charAt(i));
            if (i>0) x+=kerning.getOrDefault(""+text.charAt(i-1)+text.charAt(i),0);
            if (g!=null && g.src!=null) {
                int left=x+g.dx, top=baseline-ascent+g.dy;
                dest.set(left,top,left+g.src.width(),top+g.src.height());
                canvas.drawBitmap(atlas,g.src,dest,paint);
            }
            if (g!=null) x+=g.advance;
        }
    }

    private static final class Parser {
        private final String s;
        private int i;
        Parser(String text) { s=text; }
        private void skip() {
            while (i<s.length()) {
                char c=s.charAt(i);
                if (Character.isWhitespace(c)) i++;
                else if (c=='/' && i+1<s.length() && s.charAt(i+1)=='/') { while (i<s.length() && s.charAt(i)!='\n') i++; }
                else break;
            }
        }
        boolean more() { skip(); return i<s.length(); }
        boolean peek(char c) { skip(); return i<s.length() && s.charAt(i)==c; }
        void expect(char c) throws IOException {
            if (!peek(c)) throw new IOException("Font descriptor expected '"+c+"' at "+i);
            i++;
        }
        String word() throws IOException {
            skip();
            int start=i;
            while (i<s.length() && (Character.isLetterOrDigit(s.charAt(i)) || s.charAt(i)=='_')) i++;
            if (start==i) throw new IOException("Font descriptor expected a name at "+i);
            return s.substring(start,i);
        }
        Object value() throws IOException {
            skip();
            if (i>=s.length()) throw new IOException("Truncated font descriptor");
            char c=s.charAt(i);
            if (c=='(') {
                i++;
                List<Object> items=new ArrayList<>();
                while (!peek(')')) {
                    items.add(value());
                    if (peek(',')) i++;
                }
                i++;
                return items;
            }
            if (c=='\'' || c=='"') {
                int end=s.indexOf(c,i+1);
                if (end<0) throw new IOException("Unterminated font string");
                String text=s.substring(i+1,end);
                i=end+1;
                return text;
            }
            if (c=='-' || Character.isDigit(c)) {
                int start=i++;
                while (i<s.length() && Character.isDigit(s.charAt(i))) i++;
                return Integer.parseInt(s.substring(start,i));
            }
            return word();
        }
    }
}
