#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>

// ================= PIN =================
#define SS_PIN   5
#define RST_PIN  22
#define SERVO_PIN 13
#define SERVO_LOCK_POS 0      // posisi pintu tertutup
#define SERVO_OPEN_POS 90     // posisi pintu terbuka
#define SERVO_AUTOLOCK_POS 0  // auto lock kembali menutup
#define GREEN_LED 26
#define RED_LED   27
#define BUZZER    25
#define BUZZER_CH 0

#define BOT_TOKEN "8717804734:AAGMWv5gKdvdyAgmWv7VzSeIgKSzaaZWL5U"
#define CHAT_ID "7498041050"

WiFiClientSecure client;
UniversalTelegramBot bot(BOT_TOKEN, client);

// ================= WIFI =================
const char* ssid = "Wokwi-GUEST";
const char* password = "";

// ================= RFID =================
MFRC522 rfid(SS_PIN, RST_PIN);

// ================= WEB =================
WebServer server(80);
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP, "pool.ntp.org", 25200, 60000);

// ================= SERVO =================
Servo doorServo;

// ================= STATUS =================
enum DoorState {
  LOCKED,
  OPEN,
  AUTO_LOCKED
};

DoorState doorState = LOCKED;
bool doorOpen = false;
bool holdOpenMode = false;
bool autoLockEnabled = true;
unsigned long autoLockDelay = 5000;
bool loginSuccess = false;
unsigned long doorOpenedTime = 0;
int currentServoAngle = SERVO_LOCK_POS;

String securityStatus = "AMAN";
String systemStatus = "AMAN";
String lastNotification = "Sistem Online";

String historyLog = "";
String accessHistory = "";

struct AccessUser {
  String uid;
  String name;
};

AccessUser validUsers[] = {
  {"AB12CD34", "Pemilik"},
  {"137A928B", "Admin"},
  {"11AA22BB", "Tamu"},
  {"C0FFEE01", "Karyawan"}
};

int userCount = sizeof(validUsers) / sizeof(validUsers[0]);

String escapeJson(const String &input)
{
  String output = "";
  for(size_t i = 0; i < input.length(); i++) {
    char c = input[i];
    if(c == '"') output += "\\\"";
    else if(c == '\\') output += "\\\\";
    else if(c == '\n') output += "\\n";
    else if(c == '\r') output += "\\r";
    else if(c == '\t') output += "\\t";
    else output += c;
  }
  return output;
}

String getUserNameByUID(const String &uid)
{
  for(int i = 0; i < userCount; i++) {
    if(validUsers[i].uid == uid) {
      return validUsers[i].name;
    }
  }
  return "";
}

int totalAccess = 0;
int successAccess = 0;
int failedAccess = 0;

int accessNo = 1;

String lastUser = "-";
String lastUID = "-";
String lastStatus = "-";

// =========================================

String getTimeStamp()
{
  timeClient.update();

  time_t rawTime =
  timeClient.getEpochTime();

  struct tm *ptm =
  localtime(&rawTime);

  char buffer[40];

  sprintf(
  buffer,
  "%02d/%02d/%04d %02d:%02d:%02d",
  ptm->tm_mday,
  ptm->tm_mon + 1,
  ptm->tm_year + 1900,
  ptm->tm_hour,
  ptm->tm_min,
  ptm->tm_sec
  );

  return String(buffer);
}

void addLog(
String event,
String status,
String detail)
{

historyLog =
"<div style='background:#dbeafe;"
"color:#000000;"
"padding:12px;"
"margin-bottom:10px;"
"border-left:6px solid #60a5fa;"
"border-radius:10px;"
"box-shadow:0 2px 5px rgba(0,0,0,0.1);'>"

"<b style='color:white;background:#2563eb;padding:2px 6px;border-radius:4px;'>🕒 Jam :</b> "
+ getTimeStamp() + "<br><br>"

"<b style='color:white;background:#2563eb;padding:2px 6px;border-radius:4px;'>📌 Event :</b> "
+ event + "<br><br>"

"<b style='color:white;background:#2563eb;padding:2px 6px;border-radius:4px;'>🛡 Status :</b> "
+ status + "<br><br>"

"<b style='color:white;background:#2563eb;padding:2px 6px;border-radius:4px;'>📝 Detail :</b> "
+ detail +

"</div>"
+ historyLog;
}

// ================= RIWAYAT AKSES =================

void addAccess(
String uid,
String nama,
String status,
String metode)
{
  accessHistory =
  "<tr>"
  "<td>" + String(accessNo++) + "</td>"
  "<td>" + getTimeStamp() + "</td>"
  "<td>" + uid + "</td>"
  "<td>" + nama + "</td>"
  "<td>" + status + "</td>"
  "<td>" + metode + "</td>"
  "</tr>"
  + accessHistory;
}

// ================= TELEGRAM =================

void sendTelegram(String message);
void sendTelegram(String message)
{
  if(WiFi.status()==WL_CONNECTED)
  {
      bot.sendMessage(
      CHAT_ID,
      message,
      ""
      );

      Serial.println("Telegram terkirim:");
      Serial.println(message);
  }
}

// ================= FUNGSI BUZZER =================

void beep(int jumlah, int durasi)
{
  if(jumlah <= 0) return;
  for(int i=0;i<jumlah;i++)
  {
    ledcWriteTone(BUZZER_CH, 2000);
    delay(durasi);
    ledcWriteTone(BUZZER_CH, 0);
    delay(100);
  }
}

// ================= BUNYI BUKA =================
void beepOpen()
{
    ledcWriteTone(BUZZER_CH,2500);
    delay(120);

    ledcWriteTone(BUZZER_CH,0);
    delay(50);

    ledcWriteTone(BUZZER_CH,3000);
    delay(120);

    ledcWriteTone(BUZZER_CH,0);
}

// ================= BUNYI TUTUP =================
void beepClose()
{
    ledcWriteTone(BUZZER_CH,1500);
    delay(200);

    ledcWriteTone(BUZZER_CH,1000);
    delay(250);

    ledcWriteTone(BUZZER_CH,0);
}

void beepAutoLock()
{
    for(int i=0;i<2;i++)
    {
        ledcWriteTone(BUZZER_CH,1200);
        delay(100);
        ledcWriteTone(BUZZER_CH,0);
        delay(100);
    }
}

void autoLockDoor()
{
    Serial.println("Auto Lock Aktif");

    for(int pos = SERVO_OPEN_POS; pos >= SERVO_LOCK_POS; pos -= 5)
    {
        doorServo.write(pos);
        delay(20);
    }

    currentServoAngle = SERVO_LOCK_POS;

    beepAutoLock();

    doorState = AUTO_LOCKED;
    doorOpen = false;

    digitalWrite(GREEN_LED, LOW);
    digitalWrite(RED_LED, HIGH);

    sendTelegram(
      "🔒 AUTO LOCK\n"
      "Jam : " + getTimeStamp()
    );
}
// =========================================
void lockDoor(bool playSound=false)
{
    Serial.println("Servo menutup pintu");

    for(int pos = SERVO_OPEN_POS; pos >= SERVO_LOCK_POS; pos -= 5)
    {
        doorServo.write(pos);
        delay(20);
    }

    currentServoAngle = SERVO_LOCK_POS;

    if(playSound)
    {
        beepClose();
    }

    digitalWrite(GREEN_LED,LOW);
    digitalWrite(RED_LED,HIGH);

    doorState = LOCKED;
    doorOpen = false;

    // ================= TAMBAHKAN DI SINI =================
    systemStatus = "AMAN";
    lastNotification = "Pintu Terkunci";

    addLog(
      "PINTU TERKUNCI",
      "AMAN",
      "Servo kembali ke posisi 0°"
    );

    if(playSound)
    {
      sendTelegram(
        "🔒 Pintu Ditutup Manual\n"
        "Jam : " + getTimeStamp()
      );
    }
    // =====================================================
}

void unlockDoor(bool playSound=false)
{
    Serial.println("Servo membuka pintu");

    for(int pos = SERVO_LOCK_POS; pos <= SERVO_OPEN_POS; pos += 5)
    {
        doorServo.write(pos);
        delay(20);
    }

    currentServoAngle = SERVO_OPEN_POS;

    digitalWrite(GREEN_LED,HIGH);
    digitalWrite(RED_LED,LOW);

    if(playSound)
    {
        beepOpen();
    }

    doorState = OPEN;
    doorOpen = true;
    doorOpenedTime = millis();

    // ================= TAMBAHKAN DI SINI =================
    systemStatus = "AMAN";
    lastNotification = "Pintu Dibuka";

    addLog(
      "PINTU DIBUKA",
      "AMAN",
      "Servo bergerak ke 90°"
    );

    sendTelegram(
      "🔓 Pintu Dibuka\n"
      "Jam : " + getTimeStamp()
    );
    // =====================================================
}
// =========================================

String loginPage() {

String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>

<meta charset="UTF-8">
<meta name="viewport"
content="width=device-width,initial-scale=1.0">
<title>Smart Door Lock</title>
<style>

body{
font-family:Arial;
background:#0f172a;
color:white;
text-align:center;
padding-top:100px;
}
input{
padding:10px;
margin:5px;
width:220px;
}
button{
padding:10px 20px;
}
</style>
</head>
<body>

<h1>🔐 Smart Door Lock</h1>
<form action="/dashboard">
<input name="user" placeholder="Username"><br>
<input name="pass" type="password" placeholder="Password"><br>
<button type="submit">Login</button>

</form>

</body>
</html>
)rawliteral";

return html;
}

// =========================================

String dashboardPage() {

String doorStatus =
 doorState == OPEN ? "TERBUKA" :
 doorState == AUTO_LOCKED ? "TERKUNCI (AUTO)" :
 "TERKUNCI";

String currentTime =
getTimeStamp();
String autoLockText =
autoLockEnabled ? "AKTIF" : "MATI";
String systemColor =
(systemStatus == "AMAN") ? "#22c55e" : "#ef4444";
String doorColor =
 doorState == OPEN ? "#22c55e" :
 doorState == AUTO_LOCKED ? "#f59e0b" :
 "#ef4444";

String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">

<title>Smart Door Lock</title>

<style>

*{
margin:0;
padding:0;
box-sizing:border-box;
font-family:'Segoe UI', sans-serif;
}

body{
background: radial-gradient(circle at top, rgba(59,130,246,0.16), transparent 35%),
linear-gradient(180deg, #061025 0%, #0b1635 100%);
color:#e2e8f0;
}

.page{
display:grid;
grid-template-columns:280px 1fr;
min-height:100vh;
gap:24px;
}

.sidebar{
width:280px;
min-height:100vh;
padding:30px 20px;
background:
linear-gradient(
180deg,
#07112a 0%,
#091734 100%
);
display:flex;
flex-direction:column;
justify-content:space-between;
}

.logo{
font-size:30px;
font-weight:800;
color:white;
margin-bottom:40px;
line-height:1.3;
}

.nav a{
display:flex;
align-items:center;
gap:15px;
padding:16px 20px;
margin-bottom:14px;
border-radius:16px;
text-decoration:none;
color:#cfd8e3;
font-size:16px;
transition:0.3s;
}

.nav a:hover{
background:rgba(255,255,255,0.06);
}

.nav a.active{
background:
linear-gradient(
90deg,
#00d2ff,
#00ffb7
);
color:#fff;
font-weight:700;
box-shadow:
0 0 20px rgba(0,255,200,0.3);
}

.main{
flex:1;
padding:28px;
}

.status-box{
margin-top:24px;
padding:22px;
background:rgba(255,255,255,0.05);
border-radius:24px;
border:1px solid rgba(148,163,184,0.12);
}

.status-box h4{
margin-bottom:12px;
color:#cbd5e1;
font-size:14px;
}

.status-box p{
margin:6px 0;
color:#e2e8f0;
font-size:14px;
}

.system-card{
margin-top:30px;
padding:20px;
border-radius:20px;
background:rgba(255,255,255,0.03);
border:1px solid rgba(255,255,255,0.08);
}

.system-card h3{
margin:10px 0;
}

.system-card p{
margin:8px 0;
font-size:14px;
color:#cfd8e3;
}

.online-dot{
width:10px;
height:10px;
border-radius:50%;
background:#00ff88;
}

.admin-card{
margin-top:20px;
padding:18px;
display:flex;
align-items:center;
gap:15px;
border-radius:18px;
background:rgba(255,255,255,0.04);
}

.avatar{
width:50px;
height:50px;
border-radius:50%;
background:linear-gradient(
45deg,
#00ffcc,
#00aaff
);
display:flex;
justify-content:center;
align-items:center;
font-size:24px;
}

.topbar-left{
display:flex;
align-items:center;
gap:18px;
}

.topbar-right{
display:flex;
align-items:center;
gap:12px;
flex-wrap:wrap;
}

.page-subtitle{
margin-top:6px;
color:#94a3b8;
}

.menu-icon{
width:44px;
height:44px;
display:flex;
align-items:center;
justify-content:center;
border-radius:16px;
background:rgba(255,255,255,0.05);
font-size:22px;
}

.card .detail{
margin-top:14px;
color:#cbd5e1;
line-height:1.7;
}

.value{
font-size:36px;
line-height:1.1;
}

.header{
display:flex;
justify-content:space-between;
align-items:center;
margin-bottom:24px;
}

.cards{
display:grid;
grid-template-columns:repeat(4,minmax(0,1fr));
gap:18px;
}

.card{
background:rgba(255,255,255,0.05);
border:1px solid rgba(148,163,184,0.12);
padding:24px;
border-radius:24px;
box-shadow:0 24px 60px rgba(0,0,0,0.18);
}

.status-card{
display:flex;
align-items:center;
gap:20px;
}

.icon-circle{
width:70px;
height:70px;
border-radius:50%;
display:flex;
justify-content:center;
align-items:center;
font-size:32px;
flex-shrink:0;
}

.green-icon{
background:rgba(34,197,94,.2);
}

.blue-icon{
background:rgba(59,130,246,.2);
}

.purple-icon{
background:rgba(168,85,247,.2);
}

.orange-icon{
background:rgba(249,115,22,.2);
}

.card-info{
flex:1;
}

.card h3{
margin-bottom:16px;
font-size:14px;
color:#94a3b8;
letter-spacing:0.08em;
text-transform:uppercase;
}

.card p,
.card .value{
font-size:26px;
font-weight:700;
line-height:1.2;
}

.green{color:#22c55e;}
.blue{color:#60a5fa;}
.purple{color:#a78bfa;}
.orange{color:#f97316;}

.control-grid{
display:grid;
grid-template-columns:repeat(2,minmax(0,1fr));
gap:18px;
}

.btn{
width:100%;
padding:16px 20px;
border:none;
border-radius:18px;
font-size:16px;
font-weight:700;
cursor:pointer;
letter-spacing:0.02em;
}

.btn-open, .btn-close, .btn-hold, .btn-auto {
width:100%;
padding:18px 20px;
border:none;
border-radius:20px;
font-size:16px;
font-weight:700;
color:#fff;
cursor:pointer;
}

.btn-open{background:linear-gradient(180deg,#16a34a,#22c55e);}
.btn-close{background:linear-gradient(180deg,#dc2626,#f87171);}
.btn-hold{background:linear-gradient(180deg,#0ea5e9,#3b82f6);}
.btn-auto{background:linear-gradient(180deg,#c2410c,#f59e0b);}

.open{
background:#22c55e;
color:#fff;
}

.close{
background:#ef4444;
color:#fff;
}

.pill{
display:inline-flex;
align-items:center;
gap:10px;
padding:12px 16px;
border-radius:16px;
background:rgba(255,255,255,0.06);
color:#cbd5e1;
}

.table-box{
margin-top:20px;
background:rgba(255,255,255,0.05);
padding:24px;
border-radius:24px;
border:1px solid rgba(148,163,184,0.12);
}

table{
width:100%;
border-collapse:collapse;
}

table th{
background:rgba(255,255,255,0.07);
color:#cbd5e1;
padding:14px;
text-align:left;
}

table td{
padding:14px;
border-bottom:1px solid rgba(148,163,184,0.12);
color:#e2e8f0;
}

.success{
color:#22c55e;
font-weight:700;
}

.failed{
color:#ef4444;
font-weight:700;
}

.stats{
display:grid;
grid-template-columns:repeat(4,minmax(0,1fr));
gap:18px;
}

.stat{
background:rgba(255,255,255,0.05);
padding:24px;
border-radius:24px;
border:1px solid rgba(148,163,184,0.12);
text-align:center;
}

.bottom-grid{
display:grid;
grid-template-columns:1fr 1fr;
gap:18px;
margin-top:24px;
}

@media(max-width:1080px){
.cards, .stats, .bottom-grid, .control{
  grid-template-columns:1fr;
}

.sidebar{
  width:100%;
  min-height:auto;
}

.main{padding:20px;}
}

</style>
</head>

<body>
<div class="page">
<div class="sidebar">

<div class="logo">
<h2>🔐 SMART<br>DOOR LOCK</h2>
</div>

<div class="nav">

<a class="active" href="#">
🏠 <span>Beranda</span>
</a>

<a href="#">
🕘 <span>Riwayat Akses</span>
</a>

<a href="#">
👤 <span>Pengguna</span>
</a>

<a href="#">
📄 <span>Pintu & Perangkat</span>
</a>

<a href="#">
🔔 <span>Notifikasi</span>
</a>

<a href="#">
⚙️ <span>Pengaturan</span>
</a>

<a href="#">
ℹ️ <span>Tentang Sistem</span>
</a>

</div>

<div class="system-card">
<div class="online-dot"></div>

<h3>Sistem Online</h3>

<p>ESP32 Terkoneksi</p>
<p>IP Address: IP_ADDRESS</p>
<p>Uptime: 2 Hari 14 Jam</p>
</div>

<div class="admin-card">
<div class="avatar">👤</div>

<div>
<b>Admin</b><br>
<span>Administrator</span>
</div>

<div style="margin-left:auto;">⌄</div>
</div>

</div>

<div class="main">

<div class="header">
<div class="topbar-left">
<div class="menu-icon">≡</div>
<div>
<h1>Dashboard</h1>
<p class="page-subtitle">Monitor smart door lock secara real time</p>
</div>
</div>
<div class="topbar-right">
<div class="pill">📶 WiFi: WIFI_STATUS</div>
<div class="pill">🕒 TIME_TEXT</div>
</div>
</div>

<div class="card status-card">
    <div class="icon-circle green-icon">🔒</div>

    <div class="card-info">
        <h3>Status Pintu</h3>
        <div id="door-status" class="value"
        style="color:DOOR_COLOR">
            DOOR_TEXT
        </div>

        <div class="detail">
            Pintu terkunci dan aman.
        </div>
    </div>
</div>

<div class="card status-card">
    <div class="icon-circle blue-icon">💳</div>

    <div class="card-info">
        <h3>RFID Status</h3>
        <div class="value blue">
            TERHUBUNG
        </div>

        <div class="detail">
            MFRC522 Ready
        </div>
    </div>
</div>

<div class="card status-card">
    <div class="icon-circle purple-icon">🛡</div>

    <div class="card-info">
        <h3>Sistem Status</h3>

        <div id="system-status"
        class="value"
        style="color:SYSTEM_COLOR">
            SYSTEM_STATUS
        </div>

        <div class="detail">
            Sistem berjalan normal.
        </div>
    </div>
</div>

<div class="card status-card">
    <div class="icon-circle orange-icon">🔔</div>

    <div class="card-info">
        <h3>Notifikasi Terakhir</h3>

        <div id="notif-text"
        class="value">
            NOTIF_TEXT
        </div>

        <div class="detail">
            Informasi terbaru sistem.
        </div>
    </div>
</div>

<div class="control-grid">
<div class="card">
<h3>BUKA PINTU</h3>
<button class="btn-open" onclick="fetch('/open').then(()=>setTimeout(()=>window.location.reload(),500));">Buka Pintu</button>
</div>
<div class="card">
<h3>TUTUP PINTU</h3>
<button class="btn-close" onclick="fetch('/close').then(()=>setTimeout(()=>window.location.reload(),500));">Tutup Pintu</button>
</div>
<div class="card">
<h3>BUKA TETAP TERBUKA</h3>
<button class="btn-hold" onclick="fetch('/holdopen').then(()=>setTimeout(()=>window.location.reload(),500));">Hold Open</button>
</div>
<div class="card">
<h3>AUTO LOCK</h3>
<button id="auto-lock-button" class="btn-auto" onclick="fetch('/toggleautolock').then(()=>setTimeout(()=>refreshStatus(),500));">AUTO LOCK: <span id="auto-lock-text">AUTO_LOCK_TEXT</span></button>
</div>
</div>

<div class="stats">
<div class="card">
<h3>Akses Terakhir</h3>
<div class="detail">Nama: <span id="last-user">LAST_USER</span><br>Status: <span id="last-status" class="success">LAST_STATUS</span><br>Metode: RFID / WEB</div>
</div>
<div class="card">
<h3>Ringkasan Akses</h3>
<div class="detail">Total: <span id="total-access">TOTAL_ACCESS</span><br>Berhasil: <span id="success-access">SUCCESS_ACCESS</span><br>Ditolak: <span id="failed-access">FAILED_ACCESS</span></div>
</div>
</div>

<div class="bottom-grid">

<div class="stat">
<h2>TOTAL_ACCESS</h2>
<p>Total Akses</p>
</div>

<div class="stat">
<h2 style="color:green;">SUCCESS_ACCESS</h2>
<p>Berhasil</p>
</div>

<div class="stat">
<h2 style="color:red;">FAILED_ACCESS</h2>
<p>Ditolak</p>
</div>

</div>

<div class="bottom-grid">

<div class="table-box">

<h2>📋 Log Aktivitas Sistem</h2>
<br>

<div id="history-log">LOG_TEXT</div>

</div>

<div class="table-box">

<h2>Riwayat Akses</h2>

<br>

<table>

<tr>
<th>No</th>
<th>Waktu</th>
<th>UID</th>
<th>Nama</th>
<th>Status</th>
<th>Metode</th>
</tr>
<tbody id="access-history">
ACCESS_HISTORY
</tbody>
</table>

</div>

</div>

</div>

<script>
function refreshStatus() {
  fetch('/status')
    .then(response => response.json())
    .then(data => {
      document.getElementById('door-status').innerText = data.doorText;
      document.getElementById(
'system-status'
).innerText =
data.systemStatus;

document.getElementById(
'system-status'
).style.color =
data.systemColor;
      document.getElementById('door-status').style.color = data.doorColor;
      document.getElementById('notif-text').innerText = data.notifText;
      document.getElementById('last-user').innerText = data.lastUser;
      document.getElementById('last-status').innerText = data.lastStatus;
      document.getElementById('total-access').innerText = data.totalAccess;
      document.getElementById('success-access').innerText = data.successAccess;
      document.getElementById('failed-access').innerText = data.failedAccess;
      document.getElementById('history-log').innerHTML = data.historyLog;
      document.getElementById('access-history').innerHTML = data.accessHistory;
      document.getElementById('auto-lock-text').innerText = data.autoLockText;
    })
    .catch(err => console.log('Status reload error', err));
}

setInterval(refreshStatus, 1500);
refreshStatus();
</script>

</body>
</html>
)rawliteral";

html.replace("NOTIF_TEXT", lastNotification);
html.replace("LOG_TEXT", historyLog);

html.replace("DOOR_TEXT", doorStatus);
html.replace("TIME_TEXT", currentTime);
html.replace("WIFI_STATUS", WiFi.status() == WL_CONNECTED ? "TERHUBUNG" : "TIDAK TERHUBUNG");
html.replace("IP_ADDRESS", WiFi.localIP().toString());
html.replace("DOOR_COLOR", doorColor);
html.replace("SYSTEM_COLOR", systemColor);
html.replace("SYSTEM_STATUS", systemStatus);
html.replace("AUTO_LOCK_TEXT", autoLockText);

html.replace("TOTAL_ACCESS", String(totalAccess));
html.replace("SUCCESS_ACCESS", String(successAccess));
html.replace("FAILED_ACCESS", String(failedAccess));
html.replace("LAST_USER", lastUser);
html.replace("LAST_UID", lastUID);
html.replace("LAST_STATUS", lastStatus);
html.replace("ACCESS_HISTORY", accessHistory);

return html;
}

// =========================================

void handleRoot() {
  server.send(200, "text/html", dashboardPage());
}

void handleDashboard()
{
  server.send(
      200,
      "text/html",
      dashboardPage()
  );
}

void handleClose()
{
    holdOpenMode = false;

    lockDoor(true);

    server.send(
  200,
  "text/plain",
  "OK"
  );
}

void handleOpen() {

  holdOpenMode = false;   // ubah dari true menjadi false

  totalAccess++;
  successAccess++;

  lastUser = "Admin";
  lastUID = "-";
  lastStatus = "BERHASIL";

  addAccess(
    "-",
    "Admin",
    "Berhasil",
    "WEB"
  );

  unlockDoor(true);

  server.send(
    200,
    "text/plain",
    "OK"
  );
}

void handleHoldOpen()
{
    holdOpenMode = true;

    totalAccess++;
    successAccess++;

    lastUser = "Admin";
    lastUID = "-";
    lastStatus = "HOLD OPEN";

    addAccess(
      "-",
      "Admin",
      "Hold Open",
      "WEB"
    );

    unlockDoor(true);

    lastNotification = "Mode Hold Open Aktif";

    addLog(
      "HOLD OPEN",
      "AMAN",
      "Pintu tetap terbuka sampai ditutup manual"
    );

    server.send(
      200,
      "text/plain",
      "OK"
    );
}

void handleToggleAutoLock()
{
    autoLockEnabled = !autoLockEnabled;

    lastNotification =
      autoLockEnabled ?
      "Auto lock diaktifkan" :
      "Auto lock dinonaktifkan";

    addLog(
      "AUTO LOCK",
      "AMAN",
      autoLockEnabled ?
        "Auto lock dinyalakan" :
        "Auto lock dimatikan"
    );

    server.send(
      200,
      "text/plain",
      "OK"
    );
}

void handleStatus()
{
  String doorStatus =
   doorState == OPEN ? "TERBUKA" :
   doorState == AUTO_LOCKED ? "TERKUNCI (AUTO)" :
   "TERKUNCI";

  String payload = "{";
  payload += "\"doorText\":\"" + escapeJson(doorStatus) + "\",";
  payload += "\"doorColor\":\"" + escapeJson(doorState == OPEN ? "#22c55e" : doorState == AUTO_LOCKED ? "#f59e0b" : "#ef4444") + "\",";
  payload += "\"systemStatus\":\"" + escapeJson(systemStatus) + "\",";
  payload += "\"systemColor\":\"" +
escapeJson(
systemStatus=="AMAN" ?
"#22c55e" :
"#ef4444"
) + "\",";
  payload += "\"notifText\":\"" + escapeJson(lastNotification) + "\",";
  payload += "\"lastUser\":\"" + escapeJson(lastUser) + "\",";
  payload += "\"lastUid\":\"" + escapeJson(lastUID) + "\",";
  payload += "\"lastStatus\":\"" + escapeJson(lastStatus) + "\",";
  payload += "\"totalAccess\":\"" + String(totalAccess) + "\",";
  payload += "\"successAccess\":\"" + String(successAccess) + "\",";
  payload += "\"failedAccess\":\"" + String(failedAccess) + "\",";
  payload += "\"historyLog\":\"" + escapeJson(historyLog) + "\",";
  payload += "\"accessHistory\":\"" + escapeJson(accessHistory) + "\",";
  payload += "\"autoLockText\":\"" + String(autoLockEnabled ? "AKTIF" : "MATI") + "\"";
  payload += "}";

  server.send(200, "application/json", payload);
}
// =========================================

void setup() {

  Serial.begin(115200);

  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);
  delay(100);

  ledcSetup(BUZZER_CH, 2000, 8);
  ledcAttachPin(BUZZER, BUZZER_CH);

  ledcWriteTone(BUZZER_CH, 0);
  delay(10);
  ledcWrite(BUZZER_CH,0);

  pinMode(BUZZER,OUTPUT);
  digitalWrite(BUZZER,LOW);

  doorServo.setPeriodHertz(50);
  doorServo.attach(SERVO_PIN, 500, 2400);

  SPI.begin(18, 19, 23, 5);

rfid.PCD_Init();

delay(1000);

Serial.println("RFID siap...");

  byte v = rfid.PCD_ReadRegister(rfid.VersionReg);

Serial.print("MFRC522 Version: ");
Serial.println(v, HEX);

if(v == 0x00 || v == 0xFF){
    Serial.println("RFID TIDAK TERDETEKSI!");
}
else{
    Serial.println("RFID TERHUBUNG");
}

  WiFi.begin(ssid, password);
  Serial.print("Menghubungkan WiFi");

  while(WiFi.status() != WL_CONNECTED){
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi Connected");
  client.setInsecure(); 
  timeClient.begin();

  Serial.print("IP : ");
  Serial.println(WiFi.localIP());

  doorServo.write(SERVO_LOCK_POS);
  currentServoAngle = SERVO_LOCK_POS;
  doorState = LOCKED;

  digitalWrite(GREEN_LED,LOW);
  digitalWrite(RED_LED,HIGH);

  addAccess(
  "-",
  "Sistem",
  "Online",
  "BOOT"
  );
  addLog(
  "SISTEM ONLINE",
  "AMAN",
  "ESP32 berhasil terkoneksi ke WiFi"
  );

  sendTelegram(
  "🟢 SMART DOOR ONLINE\n"
  "IP : " + WiFi.localIP().toString() +
  "\nJam : " + getTimeStamp()
  );

  ledcWriteTone(BUZZER_CH,0);
  ledcWrite(BUZZER_CH,0);
  digitalWrite(BUZZER,LOW);

  server.on("/", handleRoot);
  server.on("/dashboard", handleDashboard);
  server.on("/open", handleOpen);
  server.on("/close", handleClose);
  server.on("/holdopen", handleHoldOpen);
  server.on("/toggleautolock", handleToggleAutoLock);
  server.on("/status", handleStatus);

  server.begin();
  Serial.println("Web Server Aktif");
}

// =========================================

void loop() {

  server.handleClient();

  // AUTO LOCK
  if(
    doorState == OPEN &&
    !holdOpenMode &&
    autoLockEnabled &&
    millis() - doorOpenedTime > autoLockDelay
)
{
    autoLockDoor();

    lastUser = "Sistem";
    lastUID = "-";
    lastStatus = "AUTO LOCK";
}

  // RFID
  if (rfid.PICC_IsNewCardPresent())
{
    Serial.println("Kartu terdeteksi");

    if(rfid.PICC_ReadCardSerial())
    {
        Serial.println("Membaca UID...");

      String uid = "";
      for(byte i=0;i<rfid.uid.size;i++)
      {
        if(rfid.uid.uidByte[i] < 0x10)
        {
          uid += "0";
        }

        uid += String(
          rfid.uid.uidByte[i],
          HEX
        );
      }

      uid.toUpperCase();
      Serial.print("UID : ");
      Serial.println(uid);

      String nama = getUserNameByUID(uid);
      if (nama != "") {
        totalAccess++;
        successAccess++;

        lastUser = nama;
        lastUID = uid;
        lastStatus = "BERHASIL";

        addAccess(
          uid,
          nama,
          "Berhasil",
          "RFID"
        );

        securityStatus = "AMAN";
        addLog(
          "RFID VALID",
          "AMAN",
          "UID Cocok : " + uid + " (" + nama + ")"
        );
        sendTelegram(
          "✅ AKSES " + nama + "\n"
          "Status : AMAN\n"
          "Jam : " + getTimeStamp()
        );

        unlockDoor(true);
      }
      else {
        totalAccess++;
        failedAccess++;

        lastUser = "Tidak Dikenal";
        lastUID = uid;
        lastStatus = "DITOLAK";

        addAccess(
          uid,
          "Tidak Dikenal",
          "Ditolak",
          "RFID"
        );

        securityStatus = "BAHAYA";
        addLog(
          "PERCOBAAN PEMBOBOLAN",
          "BAHAYA",
          "UID Tidak Dikenali : " + uid
        );
        sendTelegram(
          "🚨 WARNING !!!\n"
          "PERCOBAAN PEMBOBOLAN\n"
          "UID : " + uid +
          "\nJam : " + getTimeStamp()
        );

        digitalWrite(RED_LED,HIGH);
        beep(5,200);
      }

      rfid.PICC_HaltA();
      rfid.PCD_StopCrypto1();
      delay(1000);
    }
  }
}