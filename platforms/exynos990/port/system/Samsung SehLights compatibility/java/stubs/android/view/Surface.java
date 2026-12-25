package android.view; import android.graphics.Canvas; import android.graphics.Rect; public class Surface {
    public boolean isValid() { return false; } public Canvas lockCanvas(Rect r) { return null; }
    public void unlockCanvasAndPost(Canvas c) { } }
