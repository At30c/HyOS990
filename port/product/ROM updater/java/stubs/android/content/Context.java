// SPDX-License-Identifier: GPL-3.0-or-later
package android.content;
/** Compilation stub (not included in the APK). */
public abstract class Context {
    public static final int MODE_PRIVATE = 0;
    public abstract Context getApplicationContext();
    public abstract String getPackageName();
    public abstract SharedPreferences getSharedPreferences(String name, int mode);
    public final <T> T getSystemService(Class<T> c) { throw new RuntimeException("stub"); }
}
