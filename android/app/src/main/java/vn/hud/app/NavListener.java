package vn.hud.app;

import android.app.Notification;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.Icon;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;

/** Đọc thông báo dẫn đường của Google Maps hoặc app khai báo loại "navigation". */
public class NavListener extends NotificationListenerService {
    static volatile String nav = "N:";
    static volatile String icon = "";
    static volatile String source = "";
    private String activeKey;

    @Override public void onListenerConnected() {
        StatusBarNotification[] list = getActiveNotifications();
        if (list != null) for (StatusBarNotification s : list) onNotificationPosted(s);
    }

    @Override public void onNotificationPosted(StatusBarNotification sbn) {
        Notification n = sbn.getNotification();
        boolean maps = sbn.getPackageName().equals("com.google.android.apps.maps");
        boolean navigation = Notification.CATEGORY_NAVIGATION.equals(n.category);
        if (!sbn.isOngoing() || !(maps || navigation)) return;

        String title = get(n, Notification.EXTRA_TITLE);
        String text = get(n, Notification.EXTRA_TEXT);
        String sub = get(n, Notification.EXTRA_SUB_TEXT);
        if (title.isEmpty() && text.isEmpty()) return;

        activeKey = sbn.getKey();
        source = sbn.getPackageName();
        nav = "N:" + title + "|" + text + "|" + sub;
        String hex = toHex(n.getLargeIcon());
        if (!hex.isEmpty()) icon = "I:" + hex;
    }

    @Override public void onNotificationRemoved(StatusBarNotification sbn) {
        if (sbn.getKey().equals(activeKey)) {
            activeKey = null;
            nav = "N:";
            icon = "";
            source = "";
        }
    }

    private static String get(Notification n, String key) {
        CharSequence c = n.extras.getCharSequence(key);
        if (c == null) return "";
        String s = c.toString().replace('|', '/').replace('\n', ' ');
        return s.length() > 60 ? s.substring(0, 60) : s;
    }

    private String toHex(Icon source) {
        if (source == null) return "";
        Drawable d = source.loadDrawable(this);
        if (d == null) return "";
        Bitmap b = Bitmap.createBitmap(48, 48, Bitmap.Config.ARGB_8888);
        d.setBounds(0, 0, 48, 48);
        d.draw(new Canvas(b));
        int corner = b.getPixel(0, 0);
        boolean opaque = (corner >>> 24) > 128;
        StringBuilder out = new StringBuilder(576);
        for (int y = 0; y < 48; y++) {
            for (int x = 0; x < 48; x += 8) {
                int bits = 0;
                for (int k = 0; k < 8; k++) {
                    int p = b.getPixel(x + k, y);
                    boolean on = (p >>> 24) > 128 && (!opaque || differs(p, corner));
                    bits = (bits << 1) | (on ? 1 : 0);
                }
                out.append(String.format("%02x", bits));
            }
        }
        return out.toString();
    }

    private static boolean differs(int a, int b) {
        int d = 0;
        for (int shift = 0; shift <= 16; shift += 8) d += Math.abs(((a >> shift) & 255) - ((b >> shift) & 255));
        return d > 100;
    }
}
