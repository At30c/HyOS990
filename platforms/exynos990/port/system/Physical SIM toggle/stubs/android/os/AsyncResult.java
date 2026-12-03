// SPDX-License-Identifier: GPL-3.0-or-later
package android.os;
public class AsyncResult {
    public Object userObj; public Throwable exception; public Object result;
    public AsyncResult(Object uo, Object r, Throwable ex) {}
    public static AsyncResult forMessage(Message m, Object r, Throwable ex) { return null; }
}
