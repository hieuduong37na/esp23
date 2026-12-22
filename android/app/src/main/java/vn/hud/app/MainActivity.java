package vn.hud.app;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

public class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView status;
    private EditText ip;

    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            status.setText(StatsService.status);
            handler.postDelayed(this, 500);
        }
    };

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER_HORIZONTAL);
        root.setPadding(48, 120, 48, 48);

        TextView title = new TextView(this);
        title.setText("Gửi thông số điện thoại sang HUD");
        title.setTextSize(20);
        root.addView(title);

        status = new TextView(this);
        status.setTextSize(16);
        status.setPadding(0, 32, 0, 32);
        root.addView(status);

        ip = new EditText(this);
        ip.setHint("IP của HUD (để trống = tự tìm)");
        ip.setInputType(InputType.TYPE_CLASS_PHONE);
        ip.setText(getSharedPreferences("hud", MODE_PRIVATE).getString("ip", ""));
        root.addView(ip, new LinearLayout.LayoutParams(-1, -2));

        Button start = new Button(this);
        start.setText("BẮT ĐẦU");
        start.setOnClickListener(v -> start());
        root.addView(start);

        Button stop = new Button(this);
        stop.setText("DỪNG");
        stop.setOnClickListener(v -> stopService(new Intent(this, StatsService.class)));
        root.addView(stop);

        TextView note = new TextView(this);
        note.setText("Điện thoại và HUD phải cùng mạng WiFi. CPU là ước lượng theo xung nhịp vì Android chặn đọc tải CPU.");
        note.setPadding(0, 32, 0, 0);
        root.addView(note);
        setContentView(root);
    }

    private void start() {
        getSharedPreferences("hud", MODE_PRIVATE).edit().putString("ip", ip.getText().toString().trim()).apply();
        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1);
            return;   // bấm BẮT ĐẦU lại sau khi cấp quyền
        }
        Intent i = new Intent(this, StatsService.class);
        i.putExtra("ip", ip.getText().toString());
        startForegroundService(i);
    }

    @Override protected void onResume() { super.onResume(); handler.post(refresh); }
    @Override protected void onPause() { super.onPause(); handler.removeCallbacks(refresh); }
}
