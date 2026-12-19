// SPDX-License-Identifier: MIT
package org.oriel.auto;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * A small strict JSON parser: objects become LinkedHashMap, arrays ArrayList, numbers Double, plus String, Boolean
 * and null. It exists so the browse snapshot reader is pure Java: it runs before Qt, before any Android class is
 * needed, and in a plain JDK unit test (org.json is only a stub there). Throws {@link ParseException} on bad input.
 */
final class MiniJson {
    static final class ParseException extends Exception {
        ParseException(String m) { super(m); }
    }

    private final String s;
    private int i;
    private int depth;

    private MiniJson(String s) { this.s = s; }

    static Object parse(String text) throws ParseException {
        MiniJson p = new MiniJson(text);
        p.ws();
        Object v = p.value();
        p.ws();
        if (p.i != p.s.length()) throw new ParseException("trailing data at " + p.i);
        return v;
    }

    private void ws() {
        while (i < s.length()) {
            char c = s.charAt(i);
            if (c == ' ' || c == '\n' || c == '\r' || c == '\t') i++; else break;
        }
    }

    private Object value() throws ParseException {
        if (i >= s.length()) throw new ParseException("unexpected end");
        char c = s.charAt(i);
        switch (c) {
            case '{': return object();
            case '[': return array();
            case '"': return string();
            case 't': lit("true"); return Boolean.TRUE;
            case 'f': lit("false"); return Boolean.FALSE;
            case 'n': lit("null"); return null;
            default: return number();
        }
    }

    private void lit(String w) throws ParseException {
        if (!s.startsWith(w, i)) throw new ParseException("bad literal at " + i);
        i += w.length();
    }

    private Map<String, Object> object() throws ParseException {
        if (++depth > 64) throw new ParseException("too deep");
        Map<String, Object> m = new LinkedHashMap<>();
        i++;
        ws();
        if (peek() == '}') { i++; depth--; return m; }
        while (true) {
            ws();
            if (peek() != '"') throw new ParseException("key expected at " + i);
            String k = string();
            ws();
            if (peek() != ':') throw new ParseException("colon expected at " + i);
            i++;
            ws();
            m.put(k, value());
            ws();
            char c = peek();
            i++;
            if (c == '}') break;
            if (c != ',') throw new ParseException("comma expected at " + (i - 1));
        }
        depth--;
        return m;
    }

    private List<Object> array() throws ParseException {
        if (++depth > 64) throw new ParseException("too deep");
        List<Object> a = new ArrayList<>();
        i++;
        ws();
        if (peek() == ']') { i++; depth--; return a; }
        while (true) {
            ws();
            a.add(value());
            ws();
            char c = peek();
            i++;
            if (c == ']') break;
            if (c != ',') throw new ParseException("comma expected at " + (i - 1));
        }
        depth--;
        return a;
    }

    private char peek() throws ParseException {
        if (i >= s.length()) throw new ParseException("unexpected end");
        return s.charAt(i);
    }

    private String string() throws ParseException {
        StringBuilder b = new StringBuilder();
        i++;   // opening quote
        while (true) {
            if (i >= s.length()) throw new ParseException("unterminated string");
            char c = s.charAt(i++);
            if (c == '"') return b.toString();
            if (c != '\\') { b.append(c); continue; }
            if (i >= s.length()) throw new ParseException("bad escape");
            char e = s.charAt(i++);
            switch (e) {
                case '"': b.append('"'); break;
                case '\\': b.append('\\'); break;
                case '/': b.append('/'); break;
                case 'b': b.append('\b'); break;
                case 'f': b.append('\f'); break;
                case 'n': b.append('\n'); break;
                case 'r': b.append('\r'); break;
                case 't': b.append('\t'); break;
                case 'u':
                    if (i + 4 > s.length()) throw new ParseException("bad unicode escape");
                    try { b.append((char) Integer.parseInt(s.substring(i, i + 4), 16)); }
                    catch (NumberFormatException x) { throw new ParseException("bad unicode escape"); }
                    i += 4;
                    break;
                default: throw new ParseException("bad escape \\" + e);
            }
        }
    }

    private Double number() throws ParseException {
        int st = i;
        while (i < s.length() && "+-0123456789.eE".indexOf(s.charAt(i)) >= 0) i++;
        if (st == i) throw new ParseException("unexpected character at " + i);
        try { return Double.valueOf(s.substring(st, i)); }
        catch (NumberFormatException x) { throw new ParseException("bad number at " + st); }
    }
}
