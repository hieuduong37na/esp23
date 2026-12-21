package vn.hud.app;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.GridLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.ArrayList;

public class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView status, speed, limit;

    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            status.setText(HudService.status + "\n" + (NavListener.source.isEmpty() ? "Chưa có chỉ đường" : "Chỉ đường: " + NavListener.source));
            speed.setText(HudService.speed < 0 ? "--" : String.valueOf(HudService.speed));
            limit.setText("Giới hạn: " + (HudService.limit > 0 ? HudService.limit + " km/h" : "tắt"));
            speed.setTextColor(HudService.limit > 0 && HudService.speed > HudService.limit ? 0xFFFF3030 : 0xFF30FF60);
            handler.postDelayed(this, 500);
        }
    };

    private TextView text(LinearLayout parent, int size) {
        TextView t = new TextView(this);
        t.setTextSize(size);
        t.setGravity(Gravity.CENTER);
        parent.addView(t);
        return t;
    }

    private Button button(String label, Runnable action) {
        Button b = new Button(this);
        b.setText(label);
        b.setOnClickListener(v -> action.run());
        return b;
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        HudService.limit = getSharedPreferences("hud", MODE_PRIVATE).getInt("limit", 50);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);
        root.setPadding(32, 96, 32, 32);
        status = text(root, 16);
        speed = text(root, 96);
        limit = text(root, 22);

        GridLayout grid = new GridLayout(this);
        grid.setColumnCount(3);
        for (int v : new int[]{0, 30, 40, 50, 60, 70, 80, 90, 100, 120}) {
            grid.addView(button(v == 0 ? "Tắt" : String.valueOf(v), () -> {
                HudService.limit = v;
                getSharedPreferences("hud", MODE_PRIVATE).edit().putInt("limit", v).apply();
            }));
        }
        root.addView(grid, new LinearLayout.LayoutParams(-2, -2));
        root.addView(button("CẤP QUYỀN ĐỌC CHỈ ĐƯỜNG",
                () -> startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))));
        root.addView(button("BẮT ĐẦU", this::start));
        root.addView(button("DỪNG", () -> stopService(new Intent(this, HudService.class))));
        setContentView(root);
    }

    private void start() {
        ArrayList<String> need = new ArrayList<>();
        need.add(Manifest.permission.ACCESS_FINE_LOCATION);
        need.add(Manifest.permission.ACCESS_COARSE_LOCATION);
        if (Build.VERSION.SDK_INT >= 31) {
            need.add(Manifest.permission.BLUETOOTH_SCAN);
            need.add(Manifest.permission.BLUETOOTH_CONNECT);
        }
        if (Build.VERSION.SDK_INT >= 33) need.add(Manifest.permission.POST_NOTIFICATIONS);
        need.removeIf(p -> checkSelfPermission(p) == PackageManager.PERMISSION_GRANTED);
        need.remove(Manifest.permission.POST_NOTIFICATIONS);   // không bắt buộc

        if (need.isEmpty()) {
            startForegroundService(new Intent(this, HudService.class));
        } else {
            if (Build.VERSION.SDK_INT >= 33) need.add(Manifest.permission.POST_NOTIFICATIONS);
            requestPermissions(need.toArray(new String[0]), 1);
        }
    }

    @Override public void onRequestPermissionsResult(int code, String[] perms, int[] results) {
        for (int i = 0; i < perms.length; i++) {
            if (results[i] != PackageManager.PERMISSION_GRANTED
                    && !perms[i].equals(Manifest.permission.POST_NOTIFICATIONS)) {
                HudService.status = "Thiếu quyền Vị trí (chính xác) hoặc Bluetooth";
                return;
            }
        }
        if (results.length > 0) start();
    }

    @Override protected void onResume() { super.onResume(); handler.post(refresh); }
    @Override protected void onPause() { super.onPause(); handler.removeCallbacks(refresh); }
}
