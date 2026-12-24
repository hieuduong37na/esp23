package vn.hud.app;

import android.app.ActivityManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.net.DhcpInfo;
import android.net.TrafficStats;
import android.net.wifi.WifiManager;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.StatFs;
import android.os.SystemClock;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/** Gửi pin, CPU (ước lượng), RAM, bộ nhớ, mạng của điện thoại sang HUD qua WiFi (UDP 4210). */
public class StatsService extends Service {
    static volatile String status = "Chưa chạy";
    private static final int PORT = 4210;

    private volatile boolean running;
    private Thread worker;
    private PowerManager.WakeLock wakeLock;
    private WifiManager.WifiLock wifiLock;

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        if (running) return START_NOT_STICKY;
        running = true;
        final String hudIp = intent != null && intent.getStringExtra("ip") != null
                ? intent.getStringExtra("ip").trim() : "";

        NotificationChannel ch = new NotificationChannel("stats", "HUD Stats", NotificationManager.IMPORTANCE_LOW);
        getSystemService(NotificationManager.class).createNotificationChannel(ch);
        Notification n = new Notification.Builder(this, "stats")
                .setContentTitle("Đang gửi thông số điện thoại sang HUD")
                .setSmallIcon(android.R.drawable.ic_dialog_info)
                .build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        else startForeground(1, n);

        wakeLock = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "hud:stats");
        wakeLock.acquire(12 * 60 * 60 * 1000L);
        final WifiManager wm = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
        wifiLock = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "hud:wifi");
        wifiLock.acquire();

        worker = new Thread(() -> loop(wm, hudIp), "hud-stats");
        worker.start();
        return START_NOT_STICKY;
    }

    private void loop(WifiManager wm, String hudIp) {
        long lastRx = TrafficStats.getTotalRxBytes(), lastTx = TrafficStats.getTotalTxBytes();
        long lastTime = SystemClock.elapsedRealtime();
        try (DatagramSocket socket = new DatagramSocket()) {
            socket.setBroadcast(true);
            while (running) {
                InetAddress target = target(wm, hudIp);
                if (target == null) {
                    status = "Chưa nối WiFi";
                } else {
                    long now = SystemClock.elapsedRealtime();
                    long rx = TrafficStats.getTotalRxBytes(), tx = TrafficStats.getTotalTxBytes();
                    double dt = Math.max(0.5, (now - lastTime) / 1000.0);
                    double down = Math.max(0, rx - lastRx) * 8 / dt / 1e6;
                    double up = Math.max(0, tx - lastTx) * 8 / dt / 1e6;
                    lastRx = rx; lastTx = tx; lastTime = now;

                    byte[] data = buildLine(down, up).getBytes(StandardCharsets.UTF_8);
                    socket.send(new DatagramPacket(data, data.length, target, PORT));
                    status = "Đang gửi tới " + target.getHostAddress();
                }
                Thread.sleep(2000);
            }
        } catch (InterruptedException ignored) {
        } catch (Exception e) {
            status = "Lỗi: " + e.getMessage();
        }
    }

    private InetAddress target(WifiManager wm, String hudIp) {
        try {
            if (!hudIp.isEmpty()) return InetAddress.getByName(hudIp);
            DhcpInfo d = wm.getDhcpInfo();
            if (d == null || d.ipAddress == 0) return null;
            int mask = d.netmask != 0 ? d.netmask : 0x00FFFFFF;
            int bc = (d.ipAddress & mask) | ~mask;
            byte[] q = {(byte) bc, (byte) (bc >> 8), (byte) (bc >> 16), (byte) (bc >> 24)};
            return InetAddress.getByAddress(q);
        } catch (Exception e) {
            return null;
        }
    }

    private String buildLine(double down, double up) {
        StringBuilder s = new StringBuilder("M|AND");
        String model = Build.MODEL.replace("|", "").replace("=", "");
        s.append("|n=").append(model.length() > 10 ? model.substring(0, 10) : model);
        s.append("|t=").append(new SimpleDateFormat("HH:mm", Locale.US).format(new Date()));

        int cpu = cpuEstimate();
        if (cpu >= 0) s.append("|cpu=").append(cpu);

        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        getSystemService(ActivityManager.class).getMemoryInfo(mi);
        if (mi.totalMem > 0) {
            long used = mi.totalMem - mi.availMem;
            s.append("|ram=").append(100 * used / mi.totalMem);
            s.append(String.format(Locale.US, "|ramu=%.1f", used / 1073741824.0));
        }
        StatFs fs = new StatFs(Environment.getDataDirectory().getPath());
        if (fs.getTotalBytes() > 0)
            s.append("|dsk=").append(100 * (fs.getTotalBytes() - fs.getAvailableBytes()) / fs.getTotalBytes());

        Intent b = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (b != null) {
            int level = b.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
            int scale = b.getIntExtra(BatteryManager.EXTRA_SCALE, 100);
            int temp = b.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1);
            int st = b.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
            boolean charging = st == BatteryManager.BATTERY_STATUS_CHARGING
                    || st == BatteryManager.BATTERY_STATUS_FULL || b.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0;
            if (level >= 0 && scale > 0) s.append("|bat=").append(100 * level / scale);
            if (temp > 0) s.append("|batt=").append(temp / 10);
            s.append("|chg=").append(charging ? 1 : 0);
        }
        s.append(String.format(Locale.US, "|dn=%.1f|up=%.1f\n", down, up));
        return s.toString();
    }

    /** Android 8+ chặn đọc /proc/stat nên CPU chỉ ước lượng theo xung nhịp hiện tại / tối đa. */
    private int cpuEstimate() {
        double sum = 0;
        int count = 0;
        for (int i = 0; i < 16; i++) {
            File dir = new File("/sys/devices/system/cpu/cpu" + i + "/cpufreq");
            long cur = readLong(new File(dir, "scaling_cur_freq"));
            long max = readLong(new File(dir, "cpuinfo_max_freq"));
            if (cur > 0 && max > 0) {
                sum += (double) cur / max;
                count++;
            }
        }
        return count == 0 ? -1 : (int) Math.round(100 * sum / count);
    }

    private static long readLong(File f) {
        try (BufferedReader r = new BufferedReader(new FileReader(f))) {
            return Long.parseLong(r.readLine().trim());
        } catch (Exception e) {
            return -1;
        }
    }

    @Override public void onDestroy() {
        running = false;
        if (worker != null) worker.interrupt();
        if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        if (wifiLock != null && wifiLock.isHeld()) wifiLock.release();
        status = "Đã dừng";
        super.onDestroy();
    }
}
