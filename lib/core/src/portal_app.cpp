#include "mc/portal_app.h"
#include <stdio.h>
#include <string.h>
#include <algorithm>

namespace mc {
namespace portal {

const char* const kApIp = "192.168.4.1";

std::string jsonEscape(const std::string& s) {
  std::string o;
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      default:
        if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o += (char)c;
    }
  }
  return o;
}

bool isProbePath(const std::string& p) {
  static const char* k[] = {"/hotspot-detect.html", "/library/test/success.html", "/generate_204", "/gen_204", "/connecttest.txt", "/ncsi.txt",
                            "/redirect", "/canonical.html", "/success.txt", "/mobile/status.php", "/check_network_status.txt", "/fwlink",
                            "/kindle-wifi/wifistub.html", "/chat", "/favicon.ico"};
  for (const char* x : k) if (p == x) return true;
  return false;
}

bool validSsid(const std::string& s, std::string& err) {
  if (s.empty() || s.size() > 32) { err = "SSID must be 1..32 bytes"; return false; }
  return true;
}
bool validPass(const std::string& s, std::string& err) {
  if (!s.empty() && (s.size() < 8 || s.size() > 63)) { err = "Wi-Fi password must be 8..63 characters (empty = open network)"; return false; }
  return true;
}

const char* joinMessageZh(JoinState s, JoinFail f, bool ready) {
  switch (s) {
    case JoinState::Trying: return "正在連線…（最多約 20 秒）";
    case JoinState::Ok: return "已連線並儲存。設定完成，時鐘會自動回到主畫面。";
    case JoinState::Failed:
      if (f == JoinFail::WrongPassword) return "連不上：密碼可能不對，請再試一次。";
      if (f == JoinFail::NotFound) return "找不到這個網絡（只支援 2.4 GHz），請檢查名稱或靠近路由器。";
      return "連不上，請再試一次。";
    default: return "";
  }
}
const char* joinMessageEn(JoinState s, JoinFail f, bool ready) {
  switch (s) {
    case JoinState::Trying: return "Connecting... (up to about 20 s)";
    case JoinState::Ok: return "Connected and saved. Setup is finished; the clock returns to its normal screen.";
    case JoinState::Failed:
      if (f == JoinFail::WrongPassword) return "Could not connect: the password may be wrong. Please try again.";
      if (f == JoinFail::NotFound) return "Network not found (2.4 GHz only). Check the name or move closer to the router.";
      return "Could not connect. Please try again.";
    default: return "";
  }
}

static const char* stateName(JoinState s) {
  switch (s) {
    case JoinState::Trying: return "trying";
    case JoinState::Ok: return "ok";
    case JoinState::Failed: return "fail";
    default: return "idle";
  }
}

static Resp json(const std::string& body, int status = 200) {
  Resp r;
  r.status = status;
  r.contentType = "application/json; charset=utf-8";
  r.body = body;
  return r;
}
static Resp redirectHome() {
  Resp r;
  r.status = 302;
  r.contentType = "text/plain";
  r.location = std::string("http://") + kApIp + "/";
  return r;
}
static std::string arg(const Req& r, const char* k) {
  auto it = r.args.find(k);
  return it == r.args.end() ? std::string() : it->second;
}
static std::string errJson(const std::string& e) { return "{\"ok\":false,\"err\":\"" + jsonEscape(e) + "\"}"; }

static std::string statusJson(const JoinStatus& st) {
  std::string o = std::string("{\"state\":\"") + stateName(st.state) + "\",\"ready\":" + (st.serverReady ? "true" : "false") + ",\"zh\":\"" +
                  jsonEscape(joinMessageZh(st.state, st.why, st.serverReady)) + "\",\"en\":\"" +
                  jsonEscape(joinMessageEn(st.state, st.why, st.serverReady)) + "\"}";
  return o;
}

static std::string scanJson(const std::vector<ScanEntry>& v) {
  std::string o = "[";
  bool first = true;
  for (const ScanEntry& e : v) {
    if (!first) o += ",";
    first = false;
    o += "{\"s\":\"" + jsonEscape(e.ssid) + "\",\"r\":" + std::to_string(e.rssi) + ",\"l\":" + (e.secure ? "1" : "0") + "}";
  }
  return o + "]";
}

Resp App::handle(const Req& r) {
  // Anything addressed to another host name (captive.apple.com, connectivitycheck.gstatic.com, ...) or a probe path goes to the page.
  const bool ownHost = r.host.empty() || r.host == kApIp || r.host.rfind(std::string(kApIp) + ":", 0) == 0;
  if (!ownHost || isProbePath(r.path)) return redirectHome();
  const bool post = r.method == "POST";
  if (r.path == "/" || r.path == "/index.html") {
    ops_.activity();
    Resp o;
    o.body = pageHtml();
    return o;
  }
  if (r.path == "/api/state") {
    ops_.activity();
    std::string o = "{\"saved\":[";
    const std::vector<std::string> sv = ops_.saved();
    for (size_t i = 0; i < sv.size(); i++) o += (i ? "," : "") + std::string("\"") + jsonEscape(sv[i]) + "\"";
    const Advanced a = ops_.advanced();
    o += "],\"nets\":" + scanJson(ops_.scan(false));
    char coords[80];
    snprintf(coords, sizeof coords, "%.6f,%.6f", a.weatherLat, a.weatherLon);
    o += ",\"clock\":{\"locationAuto\":" + std::string(a.locationAuto ? "true" : "false") + ",\"utcOffset\":" + std::to_string(a.utcOffset) + ",\"weatherEnabled\":" + (a.weatherEnabled ? "true" : "false") +
         ",\"weatherName\":\"" + jsonEscape(a.weatherName) + "\",\"coordinates\":\"" + coords + "\"}";
    o += ",\"status\":" + statusJson(ops_.joinStatus()) + "}";
    return json(o);
  }
  if (r.path == "/api/scan") {
    ops_.activity();
    return json(scanJson(ops_.scan(arg(r, "rescan") == "1")));
  }
  if (r.path == "/api/status") {
    ops_.activity();
    return json(statusJson(ops_.joinStatus()));
  }
  if (r.path == "/api/join") {
    ops_.activity();
    if (!post) return json(errJson("POST only"), 405);
    const std::string ssid = arg(r, "ssid"), pass = arg(r, "pass");
    std::string err;
    if (!validSsid(ssid, err) || !validPass(pass, err)) return json(errJson(err), 400);
    if (!ops_.beginJoin(ssid, pass, arg(r, "keep") == "1", err)) return json(errJson(err.empty() ? "busy" : err), 409);
    return json("{\"ok\":true}");
  }
  if (r.path == "/api/forget") {
    ops_.activity();
    if (!post) return json(errJson("POST only"), 405);
    const bool ok = ops_.forget(arg(r, "ssid"));
    return json(ok ? "{\"ok\":true}" : errJson("not stored"));
  }
  if (r.path == "/api/advanced") {
    ops_.activity();
    if (!post) return json(errJson("POST only"), 405);
    static const char* keys[] = {"wxlat", "wxlon", "wxname", "weather", "city", "location", "utcoffset"};
    std::string err;
    for (const char* k : keys) {
      const std::string v = arg(r, k);
      if (v.empty()) continue;
      if (!ops_.setAdvanced(k, v, err)) return json(errJson(std::string(k) + ": " + err), 400);
    }
    const Advanced a = ops_.advanced();
    return json(std::string("{\"ok\":true,\"ready\":") + (a.ready ? "true" : "false") + "}");
  }
  return redirectHome();
}

// ------------------------------------------------------------------------------------------------------------------------------------
// The page. Plain ES5, no external resources, 17 px inputs (iOS does not zoom), SSIDs inserted with textContent (never as HTML).
// ------------------------------------------------------------------------------------------------------------------------------------
static const char kPage[] = R"PAGE(<!doctype html><html lang="zh-Hant"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover"><title>Meridian</title>
<style>
:root{color-scheme:light dark;--bg:#fff;--fg:#111;--mut:#666;--line:#c9c9ce;--acc:#0a66d6;--card:#f2f2f7;--ok:#1a7f37;--bad:#b3261e}
@media(prefers-color-scheme:dark){:root{--bg:#000;--fg:#f2f2f7;--mut:#a1a1a6;--line:#3a3a3c;--acc:#4da3ff;--card:#1c1c1e;--ok:#5fd07a;--bad:#ff8a80}}
*{box-sizing:border-box}body{margin:0;padding:16px 16px 40px;background:var(--bg);color:var(--fg);font:17px/1.4 -apple-system,"PingFang TC","Helvetica Neue",sans-serif;max-width:560px;margin:auto}
h1{font-size:24px;margin:4px 0 2px}h2{font-size:18px;margin:22px 0 6px}.en{color:var(--mut);font-size:14px;font-weight:400}
label{display:block;margin-top:12px;font-size:15px;color:var(--mut)}
input,select{width:100%;font-size:17px;padding:12px;margin-top:4px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--fg)}
input[type=checkbox]{width:auto;margin:0 8px 0 0;vertical-align:middle}
button{font:inherit;font-weight:600;width:100%;padding:14px;margin-top:14px;border:0;border-radius:12px;background:var(--acc);color:#fff}
button.sec{background:var(--card);color:var(--acc);border:1px solid var(--line);font-weight:500;margin-top:8px}
button.sm{width:auto;padding:8px 12px;margin:0;font-size:15px}
.net{display:flex;justify-content:space-between;align-items:center;text-align:left;font-weight:500;background:var(--card);color:var(--fg);border:1px solid var(--line);margin-top:8px}
.msg{margin-top:14px;padding:12px;border-radius:10px;background:var(--card);display:none}.msg.on{display:block}.msg.ok{border-left:6px solid var(--ok)}.msg.bad{border-left:6px solid var(--bad)}
.row{display:flex;justify-content:space-between;align-items:center;gap:10px;padding:8px 0;border-bottom:1px solid var(--line)}.row span{overflow-wrap:anywhere}
details{margin-top:22px}summary{font-size:18px;font-weight:600;padding:6px 0}.hint{font-size:13px;color:var(--mut);margin-top:4px}
</style></head><body>
<h1>設定 Wi-Fi <span class="en">Wi-Fi setup</span></h1>
<div class="hint">請選擇家裡的 Wi-Fi（只支援 2.4 GHz）。 Choose your home Wi-Fi (2.4 GHz only).</div>
<h2>附近的網絡 <span class="en">Nearby networks</span></h2>
<div id="nets"></div>
<button class="sec" id="rescan" type="button">重新搜尋 Search again</button>
<h2>連線 <span class="en">Connect</span></h2>
<label for="ssid">網絡名稱 Network name</label><input id="ssid" maxlength="32" autocapitalize="off" autocorrect="off" spellcheck="false">
<label for="pass">密碼 Password</label><input id="pass" type="password" maxlength="63" autocomplete="off" autocapitalize="off" autocorrect="off">
<label><input type="checkbox" id="show">顯示密碼 Show password</label>
<button id="go" type="button">儲存並連線 Save and connect</button>
<div id="msg" class="msg" role="status" aria-live="polite"></div>
<h2>已儲存的網絡 <span class="en">Saved networks</span></h2>
<div id="saved"></div>
<details id="adv" open><summary>時鐘與天氣 Clock and weather</summary>
<label for="utcoffset">時鐘 UTC 偏移 Clock UTC offset (hours)</label><input id="utcoffset" type="number" min="-12" max="14" step="1" inputmode="numeric"><div class="hint">香港是 +8。這只改變時鐘，不改變天氣地點。 Hong Kong is +8. This changes the clock only.</div>
<label for="location">天氣地點 Weather location</label><select id="location"><option value="fixed">固定地點 Fixed city / coordinates</option><option value="auto">自動（每次開機一次）Automatic (once per boot)</option></select>
<label for="city">選擇城市 Choose a major city</label><select id="city"><option value="">自訂座標 Custom coordinates</option><option value="hongkong">Hong Kong 香港</option><option value="tokyo">Tokyo 東京</option><option value="singapore">Singapore 新加坡</option><option value="london">London 倫敦</option><option value="newyork">New York 紐約</option><option value="losangeles">Los Angeles 洛杉磯</option><option value="sydney">Sydney 悉尼</option></select>
<div class="hint">自動地點以互聯網 IP 估算，只約略到城市，不是 GPS。 Automatic location is an approximate IP-based city lookup, not GPS.</div>
<label for="wxlat">緯度 Latitude (−90…90)</label><input id="wxlat" type="number" min="-90" max="90" step="0.0001" inputmode="decimal">
<label for="wxlon">經度 Longitude (−180…180)</label><input id="wxlon" type="number" min="-180" max="180" step="0.0001" inputmode="decimal">
<label for="wxname">地點名稱 Display name</label><input id="wxname" maxlength="24">
<label><input type="checkbox" id="weather">顯示天氣 Show weather</label>
<button id="saveadv" type="button">儲存設定 Save settings</button><div id="advmsg" class="msg" role="status"></div>
</details>
<script>
var $=function(i){return document.getElementById(i)};
function enc(o){var a=[];for(var k in o)a.push(encodeURIComponent(k)+'='+encodeURIComponent(o[k]));return a.join('&')}
function call(u,post,body,cb){var x=new XMLHttpRequest();x.open(post?'POST':'GET',u);x.timeout=10000;if(post)x.setRequestHeader('Content-Type','application/x-www-form-urlencoded');
x.onload=function(){var j=null;try{j=JSON.parse(x.responseText)}catch(e){}cb(j)};x.onerror=x.ontimeout=function(){cb(null)};x.send(post?body:null)}
function msg(el,zh,en,cls){el.className='msg on '+(cls||'');el.textContent='';var a=document.createElement('div');a.textContent=zh;var b=document.createElement('div');b.className='en';b.textContent=en;el.appendChild(a);el.appendChild(b)}
var tries=0,timer=0;
function drawNets(l){var h=$('nets');h.textContent='';if(!l||!l.length){var e=document.createElement('div');e.className='hint';e.textContent='沒有搜尋到網絡，可在下面手動輸入名稱。 None found: type the name below.';h.appendChild(e);return}
l.forEach(function(n){var b=document.createElement('button');b.type='button';b.className='net';var s=document.createElement('span');s.textContent=n.s;var t=document.createElement('span');t.className='en';t.textContent=(n.l?'有密碼 secured · ':'開放 open · ')+n.r+' dBm';b.appendChild(s);b.appendChild(t);
b.onclick=function(){$('ssid').value=n.s;$('pass').focus()};h.appendChild(b)})}
function drawSaved(l){var h=$('saved');h.textContent='';if(!l||!l.length){var e=document.createElement('div');e.className='hint';e.textContent='（沒有） none';h.appendChild(e);return}
l.forEach(function(s){var r=document.createElement('div');r.className='row';var t=document.createElement('span');t.textContent=s;var b=document.createElement('button');b.type='button';b.className='sec sm';b.textContent='忘記 Forget';
b.onclick=function(){call('/api/forget',1,enc({ssid:s}),function(){load()})};r.appendChild(t);r.appendChild(b);h.appendChild(r)})}
function load(){call('/api/state',0,null,function(j){if(!j)return;drawNets(j.nets);drawSaved(j.saved);
if(j.clock){$('utcoffset').value=j.clock.utcOffset;$('location').value=j.clock.locationAuto?'auto':'fixed';var a=j.clock.coordinates.split(',');$('wxlat').value=a[0];$('wxlon').value=a[1];$('wxname').value=j.clock.weatherName;$('weather').checked=j.clock.weatherEnabled}})}
function poll(){call('/api/status',0,null,function(j){tries++;
if(!j){if(tries>60){msg($('msg'),'失去聯絡。請看時鐘畫面，或重新連上 Meridian 網絡。','Lost contact. Look at the clock screen, or rejoin the Meridian network.','bad');return}
msg($('msg'),'等待時鐘回應…（手機可能剛重新連線）','Waiting for the clock... (your phone may be rejoining)','');timer=setTimeout(poll,1500);return}
if(j.state=='trying'){msg($('msg'),j.zh,j.en,'');timer=setTimeout(poll,1200);return}
if(j.state=='ok'){msg($('msg'),j.zh,j.en,'ok');if(!j.ready){$('adv').open=true}load();return}
if(j.state=='fail'){msg($('msg'),j.zh,j.en,'bad');$('go').disabled=false;return}
timer=setTimeout(poll,1200)})}
$('go').onclick=function(){var s=$('ssid').value;if(!s){msg($('msg'),'請先選擇或輸入網絡名稱。','Choose or type a network name first.','bad');return}
$('go').disabled=true;tries=0;msg($('msg'),'正在連線…','Connecting...','');
call('/api/join',1,enc({ssid:s,pass:$('pass').value}),function(j){if(!j){tries=0;poll();return}if(!j.ok){$('go').disabled=false;msg($('msg'),'無法開始：'+(j.err||''),'Could not start: '+(j.err||''),'bad');return}poll()})};
$('rescan').onclick=function(){$('nets').textContent='搜尋中… Searching...';call('/api/scan?rescan=1',0,null,function(j){drawNets(j||[])})};
$('show').onchange=function(){$('pass').type=this.checked?'text':'password'};
var cities={hongkong:[22.3193,114.1694,'香港'],tokyo:[35.6762,139.6503,'Tokyo'],singapore:[1.3521,103.8198,'Singapore'],london:[51.5074,-0.1278,'London'],newyork:[40.7128,-74.006,'New York'],losangeles:[34.0522,-118.2437,'Los Angeles'],sydney:[-33.8688,151.2093,'Sydney']};
$('city').onchange=function(){var c=cities[this.value];if(!c)return;$('location').value='fixed';$('wxlat').value=c[0];$('wxlon').value=c[1];$('wxname').value=c[2]};
$('saveadv').onclick=function(){var o={utcoffset:$('utcoffset').value,location:$('location').value,city:$('city').value,wxlat:$('wxlat').value,wxlon:$('wxlon').value,wxname:$('wxname').value,weather:$('weather').checked?'on':'off'};
call('/api/advanced',1,enc(o),function(j){if(!j){msg($('advmsg'),'沒有回應','No answer','bad');return}if(!j.ok){msg($('advmsg'),'未儲存：'+j.err,'Not saved: '+j.err,'bad');return}msg($('advmsg'),'已儲存。設定會在下次同步生效。','Saved. Changes apply at the next sync.','ok')})};
load();
</script></body></html>)PAGE";

std::string pageHtml() { return std::string(kPage, sizeof(kPage) - 1); }

} // namespace portal
} // namespace mc
