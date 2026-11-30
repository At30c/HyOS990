// SPDX-License-Identifier: GPL-3.0-or-later
package android.content;
/** Compilation stub (not included in the APK). */
public interface SharedPreferences {
    String getString(String key, String def);
    boolean contains(String key);
    Editor edit();
    interface Editor {
        Editor putString(String key, String value);
        Editor remove(String key);
        boolean commit();
    }
}
