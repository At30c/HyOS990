// SPDX-License-Identifier: GPL-3.0-or-later
package org.json;
/** Compilation stub (not included in the APK). */
public class JSONObject {
    public JSONObject() {}
    public JSONObject(String json) throws JSONException {}
    public JSONObject put(String name, Object value) throws JSONException { return this; }
    public JSONObject put(String name, long value) throws JSONException { return this; }
    public JSONObject put(String name, int value) throws JSONException { return this; }
    public boolean has(String name) { return false; }
    public String optString(String name) { return null; }
    public String optString(String name, String fallback) { return null; }
    public long optLong(String name, long fallback) { return 0; }
    public JSONArray optJSONArray(String name) { return null; }
    public JSONObject optJSONObject(String name) { return null; }
    public JSONObject getJSONObject(String name) throws JSONException { return null; }
    public String getString(String name) throws JSONException { return null; }
    public long getLong(String name) throws JSONException { return 0; }
    public JSONArray getJSONArray(String name) throws JSONException { return null; }
    public JSONArray names() { return null; }
    @Override public String toString() { return null; }
}
