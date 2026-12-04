#include <WiFi.h>
#include <WebServer.h>
WebServer web(80);
HardwareSerial bus(2);
String statusText="Chưa có phản hồi từ STM32",rx;
const char page[]=R"HTML(<!doctype html><html lang="vi"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Thử loa</title>
<style>body{max-width:460px;margin:10vh auto;padding:24px;background:#eff5f6;color:#173849;font:18px system-ui}main{background:white;padding:24px;border-radius:20px}input,button{box-sizing:border-box;width:100%;padding:14px;font-size:20px;border-radius:10px;margin:10px 0;border:1px solid #899}button{background:#00665c;color:white}small{color:#864710}</style>
<main><small>MÔ PHỎNG · KHÔNG KẾT NỐI NGÂN HÀNG</small><h1>Thử loa chuyển khoản</h1>
<form id="f"><label>Số tiền (đồng)<input id="v" type="number" min="1" max="4294967295" required value="125000"></label><button>Gửi đến loa</button></form>
<p id="msg"></p>Phản hồi gần nhất từ STM32<p id="st"></p></main>
<script>
const el=id=>document.getElementById(id);
el('f').onsubmit=async e=>{e.preventDefault();try{el('msg').textContent=await (await fetch('/send',{method:'POST',body:new URLSearchParams({v:el('v').value})})).text()}catch{el('msg').textContent='Kiểm tra Wi-Fi'}};
setInterval(async()=>{try{el('st').textContent=await (await fetch('/status',{cache:'no-store'})).text()}catch{el('st').textContent='Mất kết nối ESP32'}},600);
</script></html>)HTML";
void setup(){
 Serial.begin(115200);bus.begin(115200,SERIAL_8N1,16,17);
 WiFi.mode(WIFI_AP);WiFi.softAP("LoaDemo","ThuLoa2026");
 Serial.println(WiFi.softAPIP());
 web.on("/",HTTP_GET,[]{web.send(200,"text/html; charset=utf-8",page);});
 web.on("/status",HTTP_GET,[]{web.send(200,"text/plain; charset=utf-8",statusText);});
 web.on("/send",HTTP_POST,[]{
 String v=web.arg("v");bool ok=v.length()>0&&v.length()<=10;
 uint64_t x=0;for(unsigned i=0;i<v.length()&&ok;i++){ok=v[i]>='0'&&v[i]<='9';if(ok)x=x*10+v[i]-'0';}
 if(!ok||!x||x>4294967295ULL){web.send(400,"text/plain","So tien khong hop le");return;}
 statusText="Đang chờ STM32";bus.println(v);
 web.send(202,"text/plain; charset=utf-8",String("Đã gửi qua UART: ")+v+" đồng");
 });web.begin();
}
void loop(){
 web.handleClient();
 while(bus.available()){char c=bus.read();if(c=='\n'){statusText=rx;Serial.println(rx);rx="";}else if(c!='\r'&&rx.length()<100)rx+=c;}
}
