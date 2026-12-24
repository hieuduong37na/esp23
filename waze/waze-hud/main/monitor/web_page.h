#pragma once
namespace waze_hud::web {
inline constexpr char kPage[] = R"HTML(<!doctype html><html lang="vi"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>WazeHUD</title>
<style>body{font-family:sans-serif;background:#111;color:#eee;margin:0;padding:14px;max-width:520px}
h1{font-size:20px;color:#4df}h2{font-size:16px;margin:20px 0 6px;color:#fc4}
select,input,button{width:100%;box-sizing:border-box;padding:11px;margin:4px 0;font-size:16px;border-radius:8px;border:1px solid #444;background:#222;color:#eee}
button{background:#27c;border:0;font-weight:bold}.s{background:#1a1a1a;padding:10px;border-radius:8px;font-size:14px;line-height:1.5}
#m{color:#6f6;min-height:22px}</style>
<h1>WazeHUD - Cài đặt</h1><div class=s id=st>Đang tải...</div>
<h2>Chế độ hiển thị</h2>
<select id=mode><option value=0>Tự động (HUD khi có Waze Mod, còn lại hiện bảng thông số)</option>
<option value=1>Chỉ HUD lái xe</option><option value=2>Chỉ bảng thông số</option></select>
<h2>Nguồn thông số</h2>
<select id=src><option value=0>Tất cả (đổi trang mỗi 6 giây)</option><option value=1>Máy tính</option>
<option value=2>NAS</option><option value=3>Điện thoại</option></select>
<button onclick=sm()>Lưu chế độ</button>
<h2>Kết nối WiFi</h2>
<button onclick=sc()>Quét WiFi xung quanh</button>
<select id=list onchange="$('ssid').value=this.value"></select>
<input id=ssid placeholder="Tên WiFi (chỉ 2.4 GHz)"><input id=pass type=password placeholder="Mật khẩu">
<button onclick=sw()>Kết nối</button>
<button onclick=fg() style="background:#a33">Xóa WiFi đã lưu</button>
<p id=m></p>
<script>
const $=i=>document.getElementById(i);
const msg=t=>$('m').textContent=t;
const h=t=>String(t).replace(/[&<>"']/g,c=>'&#'+c.charCodeAt(0)+';');
const post=(u,b)=>fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});
async function st(){try{const j=await(await fetch('/api/status')).json();
$('st').innerHTML='WiFi: <b>'+(j.sta?h(j.ssid)+' ('+j.ip+')':(j.ssid?h(j.ssid)+' (chưa nối)':'chưa cài'))+'</b>'+
(j.ap?'<br>Đang phát WiFi cài đặt: WazeHUD-Setup':'')+'<br>Dữ liệu: máy tính '+(j.f[0]?'có':'-')+', NAS '+(j.f[1]?'có':'-')+', điện thoại '+(j.f[2]?'có':'-')+
'<br>Bộ nhớ trống: '+Math.round(j.heap/1024)+' KB';
if(!window.l){window.l=1;$('mode').value=j.mode;$('src').value=j.src}}catch(e){}}
async function sm(){await post('/api/mode','mode='+$('mode').value+'&source='+$('src').value);msg('Đã lưu chế độ.')}
async function sc(){msg('Đang quét...');try{const a=await(await fetch('/api/scan')).json();
$('list').innerHTML='<option value="">-- chọn WiFi --</option>'+a.map(x=>'<option value="'+h(x.s)+'">'+h(x.s)+' ('+x.r+' dBm)</option>').join('');
msg('Tìm thấy '+a.length+' WiFi.')}catch(e){msg('Quét lỗi, thử lại.')}}
async function sw(){const s=$('ssid').value;if(!s){msg('Hãy nhập tên WiFi.');return}
try{await post('/api/wifi','ssid='+encodeURIComponent(s)+'&pass='+encodeURIComponent($('pass').value));}catch(e){}
msg('Đã lưu. HUD đang kết nối WiFi, xem địa chỉ IP trên màn hình HUD.')}
async function fg(){await post('/api/forget','x=1');msg('Đã xóa WiFi đã lưu.')}
st();setInterval(st,4000);
</script></html>)HTML";
}  // namespace waze_hud::web
