package vn.hud.app;

import android.annotation.SuppressLint;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.media.AudioManager;
import android.media.ToneGenerator;
import android.os.*;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.TimeZone;
import java.util.UUID;

@SuppressLint("MissingPermission")
public class HudService extends Service implements LocationListener {
    static volatile int speed = -1, limit = 50;
    static volatile String status = "Chưa chạy";

    private static final UUID SERVICE = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e");
    private static final UUID RX = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e");

    private final Handler handler = new Handler(Looper.getMainLooper());
    private BluetoothLeScanner scanner;
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic rx;
    private PowerManager.WakeLock wakeLock;
    private ToneGenerator tone;
    private long lastFix;
    private int tick;
    private boolean running, scanning;

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        if (running) return START_NOT_STICKY;
        running = true;

        NotificationChannel ch = new NotificationChannel("hud", "HUD", NotificationManager.IMPORTANCE_LOW);
        getSystemService(NotificationManager.class).createNotificationChannel(ch);
        Notification n = new Notification.Builder(this, "hud")
                .setContentTitle("HUD đang gửi tốc độ")
                .setSmallIcon(android.R.drawable.ic_menu_mylocation)
                .build();
        if (Build.VERSION.SDK_INT >= 29) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION);
        else startForeground(1, n);

        wakeLock = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "hud:run");
        wakeLock.acquire(12 * 60 * 60 * 1000L);
        tone = new ToneGenerator(AudioManager.STREAM_MUSIC, 100);
        getSystemService(LocationManager.class)
                .requestLocationUpdates(LocationManager.GPS_PROVIDER, 1000, 0, this, Looper.getMainLooper());
        startScan();
        handler.post(sender);
        return START_NOT_STICKY;
    }

    // ---------- GPS ----------
    @Override public void onLocationChanged(Location loc) {
        if (!loc.hasSpeed()) return;
        int kmh = Math.round(loc.getSpeed() * 3.6f);
        speed = kmh < 3 ? 0 : kmh;          // lọc nhiễu khi đứng yên
        lastFix = SystemClock.elapsedRealtime();
    }
    @Override public void onProviderEnabled(String p) { }
    @Override public void onProviderDisabled(String p) { speed = -1; }
    @Override public void onStatusChanged(String p, int s, Bundle b) { }

    // ---------- BLE ----------
    private final ScanCallback scanCallback = new ScanCallback() {
        @Override public void onScanResult(int type, ScanResult result) {
            if (!scanning || gatt != null) return;
            stopScan();
            status = "Đang kết nối HUD...";
            gatt = result.getDevice().connectGatt(HudService.this, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
        }
        @Override public void onScanFailed(int error) {
            scanning = false;
            status = "Lỗi quét BLE: " + error;
            retry();
        }
    };

    private void startScan() {
        if (!running || scanning || gatt != null) return;
        BluetoothAdapter adapter = getSystemService(BluetoothManager.class).getAdapter();
        scanner = adapter == null ? null : adapter.getBluetoothLeScanner();
        if (scanner == null) {
            status = "Hãy bật Bluetooth";
            retry();
            return;
        }
        status = "Đang tìm HUD-C3...";
        scanning = true;
        scanner.startScan(
                Collections.singletonList(new ScanFilter.Builder().setDeviceName("HUD-C3").build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),
                scanCallback);
    }

    private void stopScan() {
        if (scanning && scanner != null) {
            try { scanner.stopScan(scanCallback); } catch (IllegalStateException ignored) { }
        }
        scanning = false;
    }

    private void retry() { handler.postDelayed(this::startScan, 7000); }

    private void drop() {
        rx = null;
        if (gatt != null) gatt.close();
        gatt = null;
    }

    private final BluetoothGattCallback gattCallback = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(BluetoothGatt g, int code, int state) {
            handler.post(() -> {
                if (!running) return;
                if (state == BluetoothProfile.STATE_CONNECTED) {
                    g.discoverServices();
                } else if (state == BluetoothProfile.STATE_DISCONNECTED) {
                    drop();
                    status = "Mất kết nối HUD";
                    retry();
                }
            });
        }
        @Override public void onServicesDiscovered(BluetoothGatt g, int code) {
            handler.post(() -> {
                BluetoothGattService s = g.getService(SERVICE);
                rx = s == null ? null : s.getCharacteristic(RX);
                tick = 0;
                status = rx != null ? "Đã kết nối HUD" : "Không thấy dịch vụ HUD";
            });
        }
    };

    private void send(String text) {
        rx.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE);
        rx.setValue(text.getBytes(StandardCharsets.US_ASCII));
        gatt.writeCharacteristic(rx);
    }

    private final Runnable sender = new Runnable() {
        @Override public void run() {
            if (!running) return;
            if (SystemClock.elapsedRealtime() - lastFix > 5000) speed = -1;
            if (speed >= 0 && limit > 0 && speed > limit) tone.startTone(ToneGenerator.TONE_PROP_BEEP2, 200);
            if (rx != null && gatt != null) {
                if (tick % 30 == 0) {        // đồng bộ giờ địa phương
                    long now = System.currentTimeMillis();
                    send("T:" + (now + TimeZone.getDefault().getOffset(now)) / 1000);
                } else if (speed >= 0) {
                    send(speed + "," + limit);
                } else {
                    send("L:" + limit);
                }
                tick++;
            }
            handler.postDelayed(this, 1000);
        }
    };

    @Override public void onDestroy() {
        running = false;
        handler.removeCallbacksAndMessages(null);
        stopScan();
        drop();
        getSystemService(LocationManager.class).removeUpdates(this);
        if (tone != null) tone.release();
        if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        speed = -1;
        status = "Đã dừng";
        super.onDestroy();
    }
}
