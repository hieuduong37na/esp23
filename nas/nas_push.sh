#!/bin/bash
# Gui thong so NAS (XPenology/DSM) sang HUD qua WiFi/LAN (UDP).
# Chay bang Task Scheduler: Triggered Task -> User-defined script -> Boot-up, user root.
HUD_IP="192.168.1.50"      # IP cua HUD (hien o man hinh cho cua HUD); nen dat DHCP reservation
PORT=4210
LABEL="NAS"
IFACE="eth0"               # card mang chinh (xem bang: ls /sys/class/net)
VOLUME="/volume1"
INTERVAL=2
DRY_RUN="${DRY_RUN:-0}"    # =1 de in ra man hinh thay vi gui

read_cpu() { read -r _ u n s i w q sq _ < /proc/stat; echo $((u+n+s+i+w+q+sq)) $((i+w)); }
read_net() { awk -v i="$IFACE:" '$1==i{print $2, $10}' /proc/net/dev; }
read_temp() {
  local f t
  for f in /sys/class/thermal/thermal_zone*/temp /sys/class/hwmon/hwmon*/temp1_input; do
    [ -r "$f" ] || continue
    t=$(cat "$f" 2>/dev/null)
    [ -n "$t" ] && [ "$t" -gt 0 ] && { echo $((t/1000)); return; }
  done
}

read -r total0 idle0 < <(read_cpu)
read -r rx0 tx0 < <(read_net)
t0=$(date +%s.%N)

while true; do
  sleep "$INTERVAL"
  read -r total1 idle1 < <(read_cpu)
  read -r rx1 tx1 < <(read_net)
  t1=$(date +%s.%N)

  cpu=$(( (100 * ( (total1-total0) - (idle1-idle0) )) / ( (total1-total0) > 0 ? (total1-total0) : 1 ) ))
  eval "$(awk '/^MemTotal/{t=$2}/^MemFree/{f=$2}/^Buffers/{b=$2}/^Cached/{c=$2}
        END{u=t-f-b-c; printf "ram=%d; ramu=%.1f", (t>0? 100*u/t:0), u/1048576}' /proc/meminfo)"
  dsk=$(df "$VOLUME" 2>/dev/null | awk 'NR==2{gsub("%","",$5); print $5}')
  [ -z "$dsk" ] && dsk=$(df / | awk 'NR==2{gsub("%","",$5); print $5}')
  speeds=$(awk -v a="$rx0" -v b="$rx1" -v c="$tx0" -v d="$tx1" -v s="$t0" -v e="$t1" \
        'BEGIN{dt=e-s; if(dt<=0)dt=1; printf "%.1f %.1f", (b-a)*8/dt/1e6, (d-c)*8/dt/1e6}')
  temp=$(read_temp)

  line="M|NAS|n=${LABEL}|t=$(date +%H:%M)|cpu=${cpu}|ram=${ram}|ramu=${ramu}|dsk=${dsk}|dn=${speeds% *}|up=${speeds#* }"
  [ -n "$temp" ] && line="$line|cput=${temp}"

  if [ "$DRY_RUN" = "1" ]; then echo "$line"; else printf '%s\n' "$line" > "/dev/udp/${HUD_IP}/${PORT}" 2>/dev/null; fi

  total0=$total1; idle0=$idle1; rx0=$rx1; tx0=$tx1; t0=$t1
done
