/*
  ECOnova river cleaner boat: 2 x L298N, 4 gear motors, phone control over Wi-Fi
  Board: ESP32 Dev Module (WROOM-32)

  Driver 1: ENA=13 IN1=27 IN2=26 IN3=25 IN4=33 ENB=32
            OUT1/2 = left paddle,  OUT3/4 = right paddle
  Driver 2: ENA=23 IN1=22 IN2=21 IN3=19 IN4=18 ENB=14
            OUT1/2 = ramp motor A, OUT3/4 = ramp motor B
  Remove the ENA/ENB jumpers. Join ESP32 GND, driver GNDs and battery negative.

  MPU6050: VCC=3V3 GND=GND SDA=5 SCL=15 (X arrow toward the bow, Z up)
  Camera: separate ESP32-CAM board, only 5V + GND from the regulator

  HC-SR04: VCC=5V GND=GND TRIG=16
           ECHO -> 1k -> GPIO34, and GPIO34 -> 2k -> GND (never wire ECHO direct)

  Phone: join Wi-Fi "ECOnova", then open http://192.168.4.1
  Serial Monitor (115200): send 1-4 to test one motor for 2 s, 0 to stop.
*/
#include <WiFi.h>
#include <esp_wifi.h>
#include <WebServer.h>
#include <Wire.h>
#include <math.h>

// ---------- Settings ----------
const char* WIFI_NAME = "ECOnova";
const char* WIFI_PASS = "cleanboat123";      // minimum 8 characters
const char* CAM_IP    = "192.168.4.100";     // matches ECOnova_Cam.ino
const unsigned long LINK_TIMEOUT_MS = 3000;  // stop if the phone goes silent
const unsigned long TEST_MS = 2000;
const int PWM_FREQ = 1000;
const int PWM_BITS = 8;                      // speed range 0-255

int drivePct = 80;                           // 0-100% (~204 PWM)
int rampPct  = 70;                           // 0-100% (~179 PWM)
int panAngle = 90;                           // UI display angle (no pan servo wired)

// ---------- Trash box sensor ----------
const int TRIG_PIN = 16, ECHO_PIN = 34;
const float EMPTY_DISTANCE_CM = 10.7;        // sensor to bottom of empty box = 0%
const float FULL_DISTANCE_CM  = 3.0;         // sensor distance at 100% full
const int FULL_PERCENT  = 100;               // stop ramp at 100%
const int RESET_PERCENT = 75;                // alarm clears at or below this

volatile unsigned long echoStart = 0, echoWidth = 0;
volatile bool echoActive = false;
float samples[5], distanceCm = -1;
int fillPercent = -1, sampleCount = 0, sampleIndex = 0;
int badReads = 0, fullHits = 0, clearHits = 0;
bool sensorLock = true;                      // sensor may stop the ramp; switchable on the website
bool binFull = false, sensorFault = true;    // ramp locked until readings are good
unsigned long lastPing = 0;

// ---------- Motors ----------
struct Motor { uint8_t in1, in2, en, channel; bool invert; };

// If a motor turns the wrong way, change its last value to true
Motor leftPaddle  = {27, 26, 13, 0, false};
Motor rightPaddle = {25, 33, 32, 1, false};
Motor rampA       = {22, 21, 23, 2, false};
Motor rampB       = {19, 18, 14, 3, false};
Motor* motors[] = {&leftPaddle, &rightPaddle, &rampA, &rampB};

WebServer server(80);
char driveCmd = 's';                         // f, b, l, r or s (matches dashboard data-d)
bool rampOn = false;
bool linkTimedOut = false;
unsigned long lastBeat = 0;
int testMotor = -1;
unsigned long testStart = 0;

// ---------- Phone page (embedded offline dashboard) ----------
const char PAGE[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#eef1f0">
<title>ECOnova</title>
<style>
:root{
  --hull:#eef1f0;
  --plate:#ffffff;
  --ink:#12181a;
  --muted:#5b696d;
  --line:#ccd4d3;
  --signal:#e84c1e;
  --jade:#0c7c66;
  --warn:#c97a00;
}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0}
body{
  min-height:100vh;
  background:var(--hull);
  color:var(--ink);
  font:15px/1.4 "Helvetica Neue",Helvetica,"Segoe UI",Arial,system-ui,sans-serif;
  padding:env(safe-area-inset-top) 0 env(safe-area-inset-bottom);
  -webkit-font-smoothing:antialiased;
}
body.lock-scroll{overflow:hidden}
button{font:inherit;color:inherit;border:0;background:none;cursor:pointer;touch-action:manipulation}
h1,h2,p{margin:0}
.num{font-variant-numeric:tabular-nums}

/* Unified hairline-ruled instrument console */
.console{
  max-width:1120px;
  margin:0 auto;
  background:var(--plate);
  border-left:1px solid var(--line);
  border-right:1px solid var(--line);
  min-height:100vh;
  display:flex;
  flex-direction:column;
}
@media (min-width:1122px){
  body{padding:18px 16px}
  .console{
    min-height:0;
    border:1px solid var(--line);
    border-radius:4px;
  }
}

/* Top rail (48px) */
.rail{
  min-height:48px;
  padding:8px 16px;
  border-bottom:1px solid var(--line);
  display:flex;
  align-items:center;
  justify-content:space-between;
  gap:12px;
  background:var(--plate);
}
.brand{display:flex;align-items:center;gap:9px;min-width:0}
.brand svg{width:24px;height:24px;flex:none}
.brand h1{font-size:18px;font-weight:700;letter-spacing:-.03em;line-height:1}
.indicators{display:flex;align-items:center;gap:16px;font-size:13px;color:var(--muted)}
.ind{display:inline-flex;align-items:center;gap:6px;white-space:nowrap}
.ind::before{content:"";width:7px;height:7px;border-radius:50%;background:var(--muted)}
.ind.ok{color:var(--ink)}
.ind.ok::before{background:var(--jade)}
.ind.warn{color:var(--warn)}
.ind.warn::before{background:var(--warn)}
.ind.bad{color:var(--signal);font-weight:600}
.ind.bad::before{background:var(--signal)}

/* Full-box alert strip */
.alert{
  padding:10px 16px;
  background:var(--signal);
  color:#fff;
  font-size:14px;
  font-weight:600;
  border-bottom:1px solid var(--line);
  display:flex;
  align-items:center;
  gap:9px;
}
.alert[hidden]{display:none}
.alert svg{width:18px;height:18px;flex:none;stroke:#fff;fill:none;stroke-width:2.2}
.alert-msg{flex:1}
.alert-mute{padding:3px 9px;border:1px solid rgba(255,255,255,.55);border-radius:3px;font-size:12px;font-weight:600;color:#fff;flex:none}
.alert-mute:hover{border-color:#fff;background:rgba(255,255,255,.12)}

/* Main ruled grid */
.grid{
  display:grid;
  grid-template-columns:1fr;
  flex:1;
}
.col-main,.col-side{display:flex;flex-direction:column;min-width:0}
@media (min-width:860px){
  .grid{grid-template-columns:minmax(0,1.45fr) minmax(300px,0.9fr)}
  .col-side{border-left:1px solid var(--line)}
}

.band{border-bottom:1px solid var(--line);min-width:0}
.col-side .band:last-child{border-bottom:0;flex:1}
@media (min-width:860px){
  .col-main .band:last-child{border-bottom:0}
}

.band-hd{
  height:40px;
  padding:0 16px;
  border-bottom:1px solid var(--line);
  display:flex;
  align-items:center;
  justify-content:space-between;
  gap:10px;
}
.band-hd h2{font-size:14px;font-weight:600;color:var(--ink)}
.band-hd .val{font-size:13px;color:var(--muted)}
.hd-acts{display:flex;align-items:center;gap:6px}
.flat-btn{
  padding:4px 10px;
  border:1px solid var(--line);
  border-radius:3px;
  font-size:12.5px;
  font-weight:500;
  color:var(--ink);
  background:var(--plate);
}
.flat-btn:hover{border-color:var(--ink)}
.flat-btn:active{background:var(--hull)}

/* Camera viewport */
.cam .vid{
  position:relative;
  aspect-ratio:4/3;
  background:var(--ink);
  overflow:hidden;
}
.cam .vid canvas,.cam .vid img{
  width:100%;
  height:100%;
  display:block;
  object-fit:cover;
}
.cam-hud{
  position:absolute;
  top:10px;
  left:10px;
  right:10px;
  z-index:3;
  display:flex;
  align-items:center;
  justify-content:space-between;
  gap:8px;
  pointer-events:none;
}
.cam-tags{display:flex;align-items:center;gap:6px}
.tag{
  display:inline-flex;
  align-items:center;
  gap:6px;
  padding:4px 9px;
  border-radius:3px;
  font-size:12.5px;
  font-weight:500;
  background:rgba(18,24,26,.82);
  color:#fff;
  border:1px solid rgba(255,255,255,.16);
}
.tag .dot{width:6px;height:6px;border-radius:50%;background:#39d4b4}
.tag.near{border-color:#f0a830;color:#ffd280}
.tag.full{background:var(--signal);border-color:var(--signal);color:#fff}
.fs-btn{
  pointer-events:auto;
  display:inline-flex;
  align-items:center;
  gap:6px;
  padding:5px 10px;
  border-radius:3px;
  font-size:12.5px;
  font-weight:500;
  background:rgba(18,24,26,.86);
  color:#fff;
  border:1px solid rgba(255,255,255,.28);
}
.fs-btn:hover{background:var(--ink);border-color:#fff}
.fs-btn svg{width:13px;height:13px;stroke:currentColor;fill:none;stroke-width:2.1;stroke-linecap:round;stroke-linejoin:round}
.cam .off{
  position:absolute;
  inset:0;
  z-index:1;
  display:flex;
  flex-direction:column;
  align-items:center;
  justify-content:center;
  text-align:center;
  padding:24px;
  color:#b7c3c6;
  background:var(--ink);
}
.cam .off b{color:#fff;font-size:15px;font-weight:600;margin-bottom:4px}
.cam .off[hidden]{display:none}

/* Fullscreen video control board */
.fsHud{display:none}
.cam.fs{
  position:fixed;
  inset:0;
  z-index:50;
  border:0;
  background:#0a0e10;
  display:flex;
  flex-direction:column;
}
.cam.fs .band-hd,.cam.fs .cam-hud{display:none}
.cam.fs .vid{flex:1;aspect-ratio:auto;min-height:0;width:100%;height:100%}
.cam.fs .fsHud{
  position:absolute;
  inset:0;
  z-index:6;
  pointer-events:none;
  display:flex;
  flex-direction:column;
  justify-content:space-between;
  padding:calc(12px + env(safe-area-inset-top)) calc(14px + env(safe-area-inset-right)) calc(14px + env(safe-area-inset-bottom)) calc(14px + env(safe-area-inset-left));
}
.fsTop{
  display:flex;
  align-items:center;
  justify-content:space-between;
  gap:10px;
  pointer-events:auto;
}
.fsTop-r{display:flex;align-items:center;gap:8px}
.fsPill{
  padding:6px 11px;
  border-radius:3px;
  font-size:13px;
  font-weight:600;
  background:rgba(18,24,26,.82);
  border:1px solid rgba(255,255,255,.18);
  color:#fff;
}
.fsPill.near{border-color:#f0a830;color:#ffd280}
.fsPill.full{background:var(--signal);border-color:var(--signal);color:#fff}
.fsRamp{
  padding:6px 12px;
  border-radius:3px;
  font-size:13px;
  font-weight:600;
  background:var(--plate);
  color:var(--ink);
  border:1px solid var(--plate);
}
.fsRamp.run{background:var(--signal);border-color:var(--signal);color:#fff}
.fsClose{
  width:36px;
  height:36px;
  border-radius:3px;
  font-size:20px;
  line-height:1;
  background:rgba(18,24,26,.82);
  border:1px solid rgba(255,255,255,.24);
  color:#fff;
  display:flex;
  align-items:center;
  justify-content:center;
}
.fsClose:hover{background:var(--ink);border-color:#fff}
.fsBoard{
  pointer-events:auto;
  align-self:center;
  width:min(100%,440px);
  display:grid;
  grid-template-columns:1fr;
  gap:12px;
  padding:12px 14px;
  border-radius:4px;
  background:rgba(18,24,26,.82);
  border:1px solid rgba(255,255,255,.16);
}
.fsPad{
  display:grid;
  grid-template-columns:repeat(3,1fr);
  grid-template-areas:". f ." "l s r" ". b .";
  gap:6px;
  max-width:240px;
  width:100%;
  margin:0 auto;
}
.fsPad button{
  height:42px;
  border-radius:3px;
  background:rgba(255,255,255,.10);
  border:1px solid rgba(255,255,255,.22);
  display:flex;
  align-items:center;
  justify-content:center;
  color:#fff;
}
.fsPad button:active{transform:translateY(1px)}
.fsPad button svg{width:19px;height:19px;stroke:currentColor;fill:none;stroke-width:2.1;stroke-linecap:round;stroke-linejoin:round}
.fsPad button.on{background:#fff;color:var(--ink);border-color:#fff}
.fsPad .stop{background:var(--signal);border-color:var(--signal);color:#fff}
.fsPad [data-d=f]{grid-area:f}.fsPad [data-d=b]{grid-area:b}.fsPad [data-d=l]{grid-area:l}.fsPad [data-d=r]{grid-area:r}.fsPad [data-d=s]{grid-area:s}
.fsSliders{display:flex;flex-direction:column;gap:8px;justify-content:center}
.fsSpd{display:flex;align-items:center;gap:10px;font-size:12.5px;color:#d6dfdf}
.fsSpd span{min-width:74px;color:#fff;font-weight:500}
.fsSpd b{min-width:34px;text-align:right;color:#fff;font-weight:600}
.fsSpd input[type=range]{flex:1;margin:0}
.fsSpd input[type=range]::-webkit-slider-runnable-track{background:rgba(255,255,255,.26)}
.fsSpd input[type=range]::-moz-range-track{background:rgba(255,255,255,.26)}
.fsSpd input[type=range]::-webkit-slider-thumb{background:#fff;border-color:#12181a}
.fsSpd input[type=range]::-moz-range-thumb{background:#fff;border-color:#12181a}

@media (orientation:landscape) and (max-height:540px){
  .fsBoard{
    width:100%;max-width:none;align-self:stretch;
    display:flex;flex-direction:row;align-items:flex-end;justify-content:space-between;
    background:transparent;border:0;padding:0;pointer-events:none;
  }
  .fsPad{
    pointer-events:auto;margin:0;width:206px;padding:10px;border-radius:4px;
    background:rgba(18,24,26,.82);border:1px solid rgba(255,255,255,.16);
  }
  .fsSliders{
    pointer-events:auto;width:min(280px,46vw);padding:12px 14px;border-radius:4px;
    background:rgba(18,24,26,.82);border:1px solid rgba(255,255,255,.16);
  }
}

/* 3D boat stage */
.stage3d{background:#dce8eb;overflow:hidden}
.stage3d canvas{
  width:100%;
  aspect-ratio:16/10;
  display:block;
  cursor:grab;
  touch-action:none;
}
.stage3d canvas:active{cursor:grabbing}
.ang-strip{
  display:grid;
  grid-template-columns:repeat(3,1fr);
  border-top:1px solid var(--line);
  background:var(--plate);
}
.ang-cell{padding:9px 12px;border-right:1px solid var(--line)}
.ang-cell:last-child{border-right:0}
.ang-cell span{display:block;font-size:12px;color:var(--muted)}
.ang-cell b{font-size:18px;font-weight:600;color:var(--ink)}

/* Square perforated trash box */
.tank{
  padding:16px;
  display:flex;
  align-items:center;
  gap:16px;
}
.tank svg{width:118px;height:118px;flex:none}
.tank-info{min-width:0;flex:1}
.pct{
  font-size:56px;
  font-weight:300;
  letter-spacing:-.04em;
  line-height:1;
  color:var(--ink);
}
.pct small{font-size:22px;color:var(--muted);margin-left:2px;font-weight:400}
.is-full .tank{background:#fdf2ee}
.is-full .pct{color:var(--signal)}
.is-near .pct{color:var(--warn)}
.tank-msg{margin-top:8px;font-size:13.5px;color:var(--ink)}
.is-full .tank-msg{color:var(--signal);font-weight:600}

/* Drive keycap pad */
.pad-wrap{padding:16px}
.pad{
  display:grid;
  grid-template-columns:repeat(3,1fr);
  grid-template-areas:". f ." "l s r" ". b .";
  gap:8px;
  max-width:300px;
  margin:0 auto;
}
.pad button{
  height:66px;
  border-radius:4px;
  background:var(--plate);
  border:1px solid #b8c2c1;
  border-bottom:3px solid #9aa7a5;
  display:flex;
  flex-direction:column;
  align-items:center;
  justify-content:center;
  gap:2px;
  font-size:12px;
  font-weight:500;
  color:var(--ink);
}
.pad button:hover{border-color:var(--ink)}
.pad button:active{transform:translateY(2px);border-bottom-width:1px}
.pad button svg{width:22px;height:22px;stroke:currentColor;fill:none;stroke-width:2;stroke-linecap:round;stroke-linejoin:round}
.pad button.on{
  background:var(--ink);
  border-color:var(--ink);
  border-bottom-color:#000;
  color:#fff;
}
.pad .stop{
  background:var(--signal);
  border-color:#c63c14;
  border-bottom-color:#9e2f0e;
  color:#fff;
  font-weight:600;
}
.pad .stop:hover{background:#d84418;border-color:#9e2f0e}
.pad [data-d=f]{grid-area:f}.pad [data-d=b]{grid-area:b}.pad [data-d=l]{grid-area:l}.pad [data-d=r]{grid-area:r}.pad [data-d=s]{grid-area:s}

/* Precision linear fader */
.fader{display:block;margin-top:16px;font-size:13px;color:var(--muted)}
.fader-row{display:flex;justify-content:space-between;align-items:center;margin-bottom:6px}
.fader-row span{color:var(--ink);font-weight:500}
.fader-row b{color:var(--ink);font-weight:600}
input[type=range]{
  width:100%;height:24px;margin:0;
  background:none;-webkit-appearance:none;appearance:none;cursor:pointer;
}
input[type=range]::-webkit-slider-runnable-track{
  height:4px;border-radius:2px;background:#cbd4d3;
}
input[type=range]::-moz-range-track{
  height:4px;border-radius:2px;background:#cbd4d3;
}
input[type=range]::-webkit-slider-thumb{
  -webkit-appearance:none;
  width:14px;height:22px;margin-top:-9px;
  border-radius:3px;
  background:var(--ink);
  border:1px solid var(--ink);
}
input[type=range]::-moz-range-thumb{
  width:14px;height:22px;
  border-radius:3px;
  background:var(--ink);
  border:1px solid var(--ink);
}

/* Ramp section */
.ramp-wrap{padding:16px}
.ramp-btn{
  width:100%;
  height:48px;
  border-radius:4px;
  font-size:15px;
  font-weight:600;
  background:var(--ink);
  color:#fff;
  border:1px solid #000;
  border-bottom:3px solid #000;
}
.ramp-btn:active{transform:translateY(2px);border-bottom-width:1px}
.ramp-btn.run{
  background:var(--signal);
  border-color:#b73812;
  border-bottom-color:#912b0c;
  color:#fff;
}
.note{margin-top:10px;font-size:12.5px;color:var(--signal);font-weight:500}
.note:empty{display:none}
.sw{
  display:flex;
  justify-content:space-between;
  align-items:center;
  gap:12px;
  margin-top:16px;
  padding-top:14px;
  border-top:1px solid var(--line);
  font-size:13.5px;
  color:var(--ink);
}
.sw input{
  appearance:none;-webkit-appearance:none;
  width:42px;height:22px;flex:none;
  border-radius:2px;
  background:#cfd8d7;
  border:1px solid #aeb9b7;
  position:relative;cursor:pointer;
}
.sw input::after{
  content:"";position:absolute;top:2px;left:2px;
  width:16px;height:16px;border-radius:1px;
  background:var(--plate);border:1px solid #8f9d9b;
  transition:transform .14s;
}
.sw input:checked{background:var(--jade);border-color:#085e4d}
.sw input:checked::after{transform:translateX(20px);border-color:#085e4d}

/* 3D Modal */
.modal{
  position:fixed;inset:0;z-index:60;
  background:rgba(18,24,26,.74);
  display:flex;align-items:center;justify-content:center;padding:16px;
}
.modal[hidden]{display:none}
.sheet{
  width:min(100%,680px);
  background:var(--plate);
  border:1px solid var(--ink);
  border-radius:4px;
  overflow:hidden;
}
.sheet canvas{width:100%;aspect-ratio:4/3;display:block;background:#dce8eb;cursor:grab;touch-action:none}
.sheet canvas:active{cursor:grabbing}
.sheet .ro{
  display:grid;grid-template-columns:repeat(3,1fr);
  border-top:1px solid var(--line);border-bottom:1px solid var(--line);
}
.sheet .ro div{padding:10px 12px;border-right:1px solid var(--line)}
.sheet .ro div:last-child{border-right:0}
.sheet .ro span{display:block;font-size:12px;color:var(--muted)}
.sheet .ro b{font-size:18px;font-weight:600}
.sheet .row{display:flex;gap:8px;padding:12px}
.sheet .row button{
  flex:1;height:40px;border-radius:3px;font-size:14px;font-weight:600;
  border:1px solid var(--line);background:var(--plate);color:var(--ink);
}
.sheet .row button:hover{border-color:var(--ink)}
.sheet .row button.pri{background:var(--ink);border-color:var(--ink);color:#fff}

.toast{
  position:fixed;left:50%;bottom:calc(18px + env(safe-area-inset-bottom));
  transform:translate(-50%,16px);opacity:0;pointer-events:none;
  padding:9px 14px;border-radius:3px;background:var(--ink);color:#fff;
  font-size:13px;font-weight:500;max-width:90vw;transition:.16s;z-index:70;
}
.toast.show{opacity:1;transform:translate(-50%,0)}
body.offline .pad,body.offline .ctl{opacity:.4;pointer-events:none}
:focus-visible{outline:2px solid var(--signal);outline-offset:2px}
@media (prefers-reduced-motion:reduce){*{animation:none!important;transition:none!important}}
</style>
</head>
<body>
<svg width="0" height="0" style="position:absolute" aria-hidden="true">
  <symbol id="i-up" viewBox="0 0 24 24"><path d="M12 19V5M5 12l7-7 7 7"/></symbol>
  <symbol id="i-down" viewBox="0 0 24 24"><path d="M12 5v14M19 12l-7 7-7-7"/></symbol>
  <symbol id="i-rl" viewBox="0 0 24 24"><path d="M4 12a8 8 0 1 0 2.4-5.7"/><path d="M4 4v4.5h4.5"/></symbol>
  <symbol id="i-rr" viewBox="0 0 24 24"><path d="M20 12a8 8 0 1 1-2.4-5.7"/><path d="M20 4v4.5h-4.5"/></symbol>
  <symbol id="i-stop" viewBox="0 0 24 24"><rect x="6" y="6" width="12" height="12" rx="1"/></symbol>
  <symbol id="i-fs" viewBox="0 0 24 24"><path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5"/></symbol>
</svg>

<div class="console">
  <header class="rail">
    <div class="brand">
      <svg viewBox="0 0 28 28" aria-hidden="true">
        <rect x="1" y="1" width="26" height="26" rx="3" fill="#12181a"/>
        <path d="M5 18.5c3 0 3-2.5 6-2.5s3 2.5 6 2.5 3-2.5 6-2.5" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round"/>
        <path d="M7 13h14l-2-4H9l-2 4z" fill="#e84c1e"/>
      </svg>
      <h1>ECOnova</h1>
    </div>
    <div class="indicators">
      <span class="ind" id="pLink">Offline</span>
      <span class="ind" id="pImu">IMU</span>
    </div>
  </header>

  <div class="alert" id="alert" role="alert" hidden>
    <svg viewBox="0 0 24 24"><path d="M12 3l10 18H2L12 3zM12 10v5M12 18v.5"/></svg>
    <span class="alert-msg">Trash box 100% full — ramp stopped</span>
    <button class="alert-mute" id="muteBtn" type="button">Mute</button>
  </div>

  <main class="grid">
    <div class="col-main">
      <!-- Live Camera -->
      <section class="band cam" id="camCard">
        <div class="band-hd">
          <h2>Camera</h2>
          <span class="val num" id="camAddr">192.168.4.100:81</span>
        </div>
        <div class="vid">
          <img id="cam" alt="Live camera view from the boat">
          <div class="off" id="camOff"><b>Camera offline</b><span>Power the ESP32-CAM and connect to ECOnova Wi-Fi.</span></div>
          <div class="cam-hud">
            <div class="cam-tags">
              <span class="tag"><span class="dot"></span>Live</span>
              <span class="tag num" id="camFillBadge">Box --%</span>
            </div>
            <button class="fs-btn" id="camFsBtn" aria-label="Open full screen video with controls">
              <svg><use href="#i-fs"/></svg>Full screen
            </button>
          </div>

          <div class="fsHud" id="fsHud">
            <div class="fsTop">
              <span class="fsPill num" id="fsPct">Box --%</span>
              <div class="fsTop-r">
                <button class="fsRamp ctl" id="fsRampBtn">Start ramp</button>
                <button class="fsClose" id="camFsClose" aria-label="Exit full screen">&times;</button>
              </div>
            </div>
            <div class="fsBoard">
              <div class="fsPad">
                <button data-d="f" aria-label="Forward"><svg><use href="#i-up"/></svg></button>
                <button data-d="l" aria-label="Left"><svg><use href="#i-rl"/></svg></button>
                <button data-d="s" class="stop" aria-label="Stop"><svg><use href="#i-stop"/></svg></button>
                <button data-d="r" aria-label="Right"><svg><use href="#i-rr"/></svg></button>
                <button data-d="b" aria-label="Back"><svg><use href="#i-down"/></svg></button>
              </div>
              <div class="fsSliders">
                <label class="fsSpd ctl"><span>Boat speed</span><input type="range" id="fsPs" min="0" max="100" step="5" value="80"><b class="num" id="fsPsV">80%</b></label>
                <label class="fsSpd ctl"><span>Ramp speed</span><input type="range" id="fsRs" min="0" max="100" step="5" value="70"><b class="num" id="fsRsV">70%</b></label>
              </div>
            </div>
          </div>
        </div>
      </section>

      <!-- Live 3D Boat -->
      <section class="band">
        <div class="band-hd">
          <h2>3D boat</h2>
          <div class="hd-acts">
            <button class="flat-btn ctl" id="zeroYawBtn">Reset</button>
            <button class="flat-btn" id="expandBtn">Expand</button>
          </div>
        </div>
        <div class="stage3d">
          <canvas id="heroCv" aria-label="Interactive 3D model of ECOnova boat on sunlit river water"></canvas>
        </div>
        <div class="ang-strip">
          <div class="ang-cell"><span>Roll</span><b class="num" id="hRoll">--</b></div>
          <div class="ang-cell"><span>Pitch</span><b class="num" id="hPitch">--</b></div>
          <div class="ang-cell"><span>Heading</span><b class="num" id="hYaw">--</b></div>
        </div>
      </section>
    </div>

    <div class="col-side">
      <!-- Square Perforated Trash Box -->
      <section class="band" id="tankCard">
        <div class="band-hd">
          <h2>Trash box</h2>
          <span class="val num" id="distTxt">--</span>
        </div>
        <div class="tank">
          <svg viewBox="0 0 136 136" aria-hidden="true">
            <defs>
              <clipPath id="bin"><rect x="10" y="14" width="100" height="108" rx="4"/></clipPath>
              <pattern id="perf" width="14" height="14" patternUnits="userSpaceOnUse">
                <polygon points="7,3 11,7 7,11 3,7" fill="rgba(18,24,26,.09)"/>
              </pattern>
            </defs>
            <rect x="10" y="14" width="100" height="108" rx="4" fill="#eef2f1"/>
            <rect x="10" y="14" width="100" height="108" rx="4" fill="url(#perf)"/>
            <g clip-path="url(#bin)">
              <rect id="trashGlow" x="10" y="122" width="100" height="0" fill="rgba(12,124,102,.08)"/>
              <g id="trashSvg"></g>
              <line id="trashLine" x1="10" x2="110" y1="122" y2="122" stroke="#0c7c66" stroke-width="1.5" stroke-dasharray="4 3"/>
            </g>
            <rect x="10" y="14" width="100" height="108" rx="4" fill="none" stroke="#12181a" stroke-width="2.2"/>
            <rect x="7" y="10" width="106" height="6" rx="1.5" fill="#12181a"/>
            <g id="ticks" stroke="#5b696d" stroke-width="1.2" fill="#5b696d" font-size="9"></g>
          </svg>
          <div class="tank-info">
            <div class="pct num"><span id="pct">--</span><small>%</small></div>
            <p class="tank-msg" id="fillMsg">Waiting for boat</p>
          </div>
        </div>
      </section>

      <!-- Drive -->
      <section class="band">
        <div class="band-hd">
          <h2>Drive</h2>
        </div>
        <div class="pad-wrap">
          <div class="pad">
            <button data-d="f" aria-label="Forward"><svg><use href="#i-up"/></svg>Forward</button>
            <button data-d="l" aria-label="Left"><svg><use href="#i-rl"/></svg>Left</button>
            <button data-d="s" class="stop" aria-label="Stop"><svg><use href="#i-stop"/></svg>Stop</button>
            <button data-d="r" aria-label="Right"><svg><use href="#i-rr"/></svg>Right</button>
            <button data-d="b" aria-label="Back"><svg><use href="#i-down"/></svg>Back</button>
          </div>
          <label class="fader ctl">
            <span class="fader-row"><span>Boat speed</span><b class="num" id="psV">80%</b></span>
            <input type="range" id="ps" min="0" max="100" step="5" value="80">
          </label>
          <p class="note" id="driveNote"></p>
        </div>
      </section>

      <!-- Ramp -->
      <section class="band">
        <div class="band-hd">
          <h2>Ramp</h2>
          <span class="val" id="rampStateLbl">Idle</span>
        </div>
        <div class="ramp-wrap">
          <button class="ramp-btn ctl" id="rampBtn">Start ramp</button>
          <label class="fader ctl">
            <span class="fader-row"><span>Ramp speed</span><b class="num" id="rsV">70%</b></span>
            <input type="range" id="rs" min="0" max="100" step="5" value="70">
          </label>
          <label class="sw ctl">
            <span>Stop when full</span>
            <input type="checkbox" id="lock" checked>
          </label>
          <p class="note" id="rampNote"></p>
        </div>
      </section>
    </div>
  </main>
</div>

<div class="modal" id="modal" hidden>
  <div class="sheet" role="dialog" aria-label="3D boat view">
    <canvas id="bigCv"></canvas>
    <div class="ro">
      <div><span>Roll</span><b class="num" id="mRoll">0&deg;</b></div>
      <div><span>Pitch</span><b class="num" id="mPitch">0&deg;</b></div>
      <div><span>Heading</span><b class="num" id="mYaw">0&deg;</b></div>
    </div>
    <div class="row">
      <button id="zeroYaw" class="ctl">Reset heading</button>
      <button class="pri" id="closeM">Close</button>
    </div>
  </div>
</div>
<div class="toast" id="toast" role="status"></div>

<script>
(()=>{
'use strict';
const $=id=>document.getElementById(id);
const clamp=(v,a,b)=>Math.min(b,Math.max(a,v));

/*3D-BEGIN*/
// ---- Offline realistic ECOnova 3D boat renderer on sunlit river water ----
const R=Math.PI/180;
const rx=(p,a)=>{const c=Math.cos(a),s=Math.sin(a);return[p[0],p[1]*c-p[2]*s,p[1]*s+p[2]*c]};
const ry=(p,a)=>{const c=Math.cos(a),s=Math.sin(a);return[p[0]*c+p[2]*s,p[1],-p[0]*s+p[2]*c]};
const rz=(p,a)=>{const c=Math.cos(a),s=Math.sin(a);return[p[0]*c-p[1]*s,p[0]*s+p[1]*c,p[2]]};
const sub3=(a,b)=>[a[0]-b[0],a[1]-b[1],a[2]-b[2]];
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const norm=v=>{const l=Math.hypot(v[0],v[1],v[2])||1;return[v[0]/l,v[1]/l,v[2]/l];};
const dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];

const BOX=[
 [[0,0,1],[[-1,-1,1],[1,-1,1],[1,1,1],[-1,1,1]]],
 [[0,0,-1],[[1,-1,-1],[-1,-1,-1],[-1,1,-1],[1,1,-1]]],
 [[1,0,0],[[1,-1,1],[1,-1,-1],[1,1,-1],[1,1,1]]],
 [[-1,0,0],[[-1,-1,-1],[-1,-1,1],[-1,1,1],[-1,1,-1]]],
 [[0,1,0],[[-1,1,1],[1,1,1],[1,1,-1],[-1,1,-1]]],
 [[0,-1,0],[[-1,-1,-1],[1,-1,-1],[1,-1,1],[-1,-1,1]]]];

function addQuad(out,pts,col,opts){
  const n=norm(cross(sub3(pts[1],pts[0]),sub3(pts[2],pts[0])));
  out.push({p:pts,n:opts?.n??n,c:col,a:opts?.a??1,
    spec:opts?.spec??0,stroke:opts?.stroke,lw:opts?.lw,two:opts?.two,bias:opts?.bias??0});
}
function addBox(out,c,s,col,opts){
  const o=opts??{},yaw=o.yaw??0,pitch=o.pitch??0;
  const xf=q=>{
    let w=[q[0]*s[0]/2,q[1]*s[1]/2,q[2]*s[2]/2];
    if(pitch)w=rx(w,pitch);
    if(yaw)w=ry(w,yaw);
    return[w[0]+c[0],w[1]+c[1],w[2]+c[2]];
  };
  for(const [n,v] of BOX){
    let nn=n;
    if(pitch)nn=rx(nn,pitch);
    if(yaw)nn=ry(nn,yaw);
    out.push({p:v.map(xf),n:nn,c:col,a:o.a??1,spec:o.spec??0,stroke:o.stroke,lw:o.lw,bias:o.bias??0});
  }
}
function addCyl(out,c,r,len,axis,col,seg=16,opts={}){
  const h=len/2;
  const pt=(t,a)=>{
    const u=Math.cos(a)*r,v=Math.sin(a)*r;
    if(axis==='z')return[c[0]+u,c[1]+v,c[2]+t];
    if(axis==='y')return[c[0]+u,c[1]+t,c[2]+v];
    return[c[0]+t,c[1]+u,c[2]+v];
  };
  const nr=a=>{
    if(axis==='z')return[Math.cos(a),Math.sin(a),0];
    if(axis==='y')return[Math.cos(a),0,Math.sin(a)];
    return[0,Math.cos(a),Math.sin(a)];
  };
  for(let i=0;i<seg;i++){
    const a0=i/seg*2*Math.PI,a1=(i+1)/seg*2*Math.PI;
    out.push({p:[pt(-h,a0),pt(h,a0),pt(h,a1),pt(-h,a1)],n:nr((a0+a1)/2),c:col,
      a:opts.a??1,spec:opts.spec??0,stroke:opts.stroke,lw:opts.lw,bias:opts.bias??0,two:opts.two});
  }
  if(!opts.open){
    for(const g of [-1,1]){
      const ring=[];for(let i=0;i<seg;i++)ring.push(pt(g*h,i/seg*2*Math.PI));
      const nn=axis==='z'?[0,0,g]:axis==='y'?[0,g,0]:[g,0,0];
      out.push({p:g>0?ring:ring.slice().reverse(),n:nn,c:opts.capCol??col,
        a:opts.a??1,spec:opts.spec??0,stroke:opts.stroke,lw:opts.lw,bias:opts.bias??0});
    }
  }
}
function addTubeZ(out,px,py,z0,z1,r0,r1,seg,zDiv,col,opts={}){
  const dz=z1-z0,dr=r1-r0,sgn=dz>=0?1:-1,ln=Math.hypot(dz,dr)||1;
  const nr=Math.abs(dz)/ln,nz=-sgn*dr/ln;
  for(let j=0;j<zDiv;j++){
    const t0=j/zDiv,t1=(j+1)/zDiv;
    const za=z0+dz*t0,zb=z0+dz*t1;
    const ra=r0+dr*t0,rb=r0+dr*t1;
    for(let i=0;i<seg;i++){
      const a0=i/seg*2*Math.PI,a1=(i+1)/seg*2*Math.PI,am=(a0+a1)/2;
      const c0=Math.cos(a0),s0=Math.sin(a0),c1=Math.cos(a1),s1=Math.sin(a1);
      const p0=[px+c0*ra,py+s0*ra,za];
      const p1=[px+c0*rb,py+s0*rb,zb];
      const p2=[px+c1*rb,py+s1*rb,zb];
      const p3=[px+c1*ra,py+s1*ra,za];
      const n=norm([Math.cos(am)*nr,Math.sin(am)*nr,nz]);
      out.push({p:sgn>0?[p0,p1,p2,p3]:[p0,p3,p2,p1],n,c:col,
        a:opts.a??1,spec:opts.spec??0,stroke:opts.stroke??'none',lw:opts.lw,bias:opts.bias??0,two:opts.two??true});
    }
  }
}
function addExtrudeX(out,x,thick,polyZY,col,opts={}){
  const x0=x-thick/2,x1=x+thick/2;
  out.push({p:polyZY.map(([z,y])=>[x1,y,z]),n:[1,0,0],c:col,spec:opts.spec??0,stroke:opts.stroke,two:true});
  out.push({p:polyZY.slice().reverse().map(([z,y])=>[x0,y,z]),n:[-1,0,0],c:col,spec:opts.spec??0,stroke:opts.stroke,two:true});
  for(let i=0;i<polyZY.length;i++){
    const [z0,y0]=polyZY[i],[z1,y1]=polyZY[(i+1)%polyZY.length];
    const n=norm([0,z1-z0,-(y1-y0)]);
    out.push({p:[[x0,y0,z0],[x0,y1,z1],[x1,y1,z1],[x1,y0,z0]],n,c:col,spec:opts.spec??0,stroke:opts.stroke,two:true});
  }
}
function addWheel(out,cx,cy,cz,side,ang){
  const WHITE=[240,244,244],HUB=[206,216,218],DARK=[28,34,38];
  const rOut=0.58,rIn=0.14,w=0.22;
  addBox(out,[cx-side*0.18,0.36,cz+0.12],[0.10,0.48,0.14],DARK,{stroke:'rgba(0,0,0,.3)'});
  addCyl(out,[cx,cy,cz],0.06,0.36,'x',HUB,10);
  addCyl(out,[cx,cy,cz],rIn,w,'x',WHITE,10,{spec:.25,stroke:'rgba(10,20,24,.24)'});
  const blades=8;
  for(let k=0;k<blades;k++){
    const a=ang+k*2*Math.PI/blades;
    const ca=Math.cos(a),sa=Math.sin(a);
    const sr=(rOut+rIn)/2;
    addBox(out,[cx,cy+sa*sr,cz+ca*sr],[0.07,rOut-rIn,0.06],WHITE,{pitch:-a+Math.PI/2,spec:.2});
    const pr=rOut+0.04;
    addBox(out,[cx,cy+sa*pr,cz+ca*pr],[w+0.04,0.22,0.045],WHITE,{pitch:-a,spec:.3,stroke:'rgba(10,24,30,.24)'});
    const a2=ang+(k+1)*2*Math.PI/blades;
    const mx=(Math.cos(a)+Math.cos(a2))*0.5*0.50;
    const my=(Math.sin(a)+Math.sin(a2))*0.5*0.50;
    const segLen=2*0.50*Math.sin(Math.PI/blades)+0.02;
    addBox(out,[cx,cy+my,cz+mx],[0.10,0.055,segLen],HUB,{pitch:-(a+a2)/2+Math.PI/2,spec:.2});
  }
}

// Model axes: x = starboard, y = up, z = bow. Matching actual ECOnova photos.
function buildBoatFaces(fill,beltPhase,wheelL,wheelR){
  const f=[];
  const PVC=[244,247,246],CAP=[22,26,30],DECK=[24,29,34],DECK_TOP=[34,40,46];
  const BELT=[42,46,50],RIB=[68,74,80],PLATE=[26,30,36];
  const GREEN=[52,172,102],WHITE3D=[244,245,241],BIN=[238,241,238],BIN_IN=[194,202,200];
  const CYL=[240,242,238],ZIP=[228,234,236],PCB=[28,112,175],RED=[210,54,48],DARK=[20,24,28];

  // 1. Twin smooth subdivided white PVC pontoons + watertight beveled black UPVC end-caps
  for(const s of [-1,1]){
    const px=s*1.68,py=0.04;
    addTubeZ(f,px,py,-2.72,3.16,0.47,0.47,24,8,PVC,{spec:.68,stroke:'none',two:false});
    // Helper for end face disk
    const addDiskZ=(z,r,dir,col,spec)=>{
      const seg=24,ring=[];
      for(let i=0;i<seg;i++){
        const a=i/seg*2*Math.PI;
        ring.push([px+Math.cos(a)*r,py+Math.sin(a)*r,z]);
      }
      f.push({p:dir>0?ring:ring.slice().reverse(),n:[0,0,dir],c:col,a:1,spec,stroke:'none',bias:0});
    };
    // Bow beveled UPVC end-cap (z = 3.16 -> 3.52)
    addTubeZ(f,px,py,3.16,3.18,0.47,0.51,24,1,CAP,{spec:.72,stroke:'none',two:false});
    addTubeZ(f,px,py,3.18,3.38,0.51,0.51,24,1,CAP,{spec:.78,stroke:'none',two:false});
    addTubeZ(f,px,py,3.38,3.47,0.51,0.44,24,1,CAP,{spec:.85,stroke:'none',two:false});
    addTubeZ(f,px,py,3.47,3.52,0.44,0.34,24,1,CAP,{spec:.82,stroke:'none',two:false});
    addDiskZ(3.52,0.34,1,[24,29,34],.55);
    // Stern beveled UPVC end-cap (z = -2.72 -> -3.08)
    addTubeZ(f,px,py,-2.72,-2.74,0.47,0.51,24,1,CAP,{spec:.72,stroke:'none',two:false});
    addTubeZ(f,px,py,-2.74,-2.94,0.51,0.51,24,1,CAP,{spec:.78,stroke:'none',two:false});
    addTubeZ(f,px,py,-2.94,-3.03,0.51,0.44,24,1,CAP,{spec:.85,stroke:'none',two:false});
    addTubeZ(f,px,py,-3.03,-3.08,0.44,0.34,24,1,CAP,{spec:.82,stroke:'none',two:false});
    addDiskZ(-3.08,0.34,-1,[24,29,34],.55);
    // Smooth white nylon zip-tie bands hugging the pontoons
    for(const z of [-2.42,-1.18,0.08,1.02]){
      addTubeZ(f,px,py,z-0.028,z+0.028,0.482,0.482,24,1,ZIP,{spec:.15,stroke:'none',bias:.04,two:false});
    }
  }

  // 2. Flat matte-black deck plate subdivided into 4x4 tiles for clean Z-sorting
  const dx0=-2.24,dx1=2.24,dz0=-3.36,dz1=1.32,tw=(dx1-dx0)/4,td=(dz1-dz0)/4;
  for(let ix=0;ix<4;ix++){
    for(let iz=0;iz<4;iz++){
      const cx=dx0+(ix+0.5)*tw,cz=dz0+(iz+0.5)*td;
      addBox(f,[cx,0.56,cz],[tw,0.10,td],DECK,{spec:.14,stroke:'rgba(255,255,255,.04)'});
    }
  }
  for(const s of [-1,1]){
    for(const z of [-2.42,-1.18,0.08,1.02]){
      addBox(f,[s*2.18,0.62,z],[0.18,0.02,0.06],ZIP,{bias:.06});
    }
  }

  // 3. Central angled conveyor ramp with spinning green pipes & closed-loop wrapping belt
  const bZ=2.92,bY=0.00,tZ=0.72,tY=1.56;
  const dx=tZ-bZ,dy=tY-bY,L=Math.hypot(dx,dy);
  const utZ=dx/L,utY=dy/L,unZ=utY,unY=-utZ;
  const rRoll=0.165,rBelt=0.184;
  const nAng=Math.atan2(unY,unZ);
  const arc=Math.PI*rBelt,loopLen=2*L+2*arc;
  const rollAng=(beltPhase*loopLen)/rRoll;
  const triPoly=[[0.54,0.61],[1.92,0.61],[2.96,-0.18],[3.14,0.02],[0.84,1.80],[0.54,1.76]];
  for(const s of [-1,1]){
    addExtrudeX(f,s*1.04,0.065,triPoly,PLATE,{spec:.18,stroke:'rgba(255,255,255,.07)'});
  }
  // Spinning green rollers with alternating green facets so rotation is clearly visible
  const GREEN_ALT=[34,136,78],segR=14,hl=0.99;
  for(const [rz0,ry0] of [[bZ,bY],[tZ,tY]]){
    for(let i=0;i<segR;i++){
      const a0=i/segR*2*Math.PI+rollAng,a1=(i+1)/segR*2*Math.PI+rollAng,am=(a0+a1)/2;
      const p0=[-hl,ry0+Math.sin(a0)*rRoll,rz0+Math.cos(a0)*rRoll];
      const p1=[ hl,ry0+Math.sin(a0)*rRoll,rz0+Math.cos(a0)*rRoll];
      const p2=[ hl,ry0+Math.sin(a1)*rRoll,rz0+Math.cos(a1)*rRoll];
      const p3=[-hl,ry0+Math.sin(a1)*rRoll,rz0+Math.cos(a1)*rRoll];
      const stripe=(i%4===0||i%4===1);
      addQuad(f,[p0,p1,p2,p3],stripe?GREEN_ALT:GREEN,{n:[0,Math.sin(am),Math.cos(am)],spec:.28,stroke:'rgba(0,0,0,.16)',two:true});
    }
    for(const s of [-1,1]){
      addCyl(f,[s*0.92,ry0,rz0],0.195,0.16,'x',WHITE3D,14,{spec:.32,stroke:'rgba(0,0,0,.16)'});
    }
  }
  // Straight top & underside belt runs
  const N=10,bw=0.80,beltN=[0,unY,unZ],beltNB=[0,-unY,-unZ];
  for(let i=0;i<N;i++){
    const u0=i/N,u1=(i+1)/N;
    const z0=bZ+dx*u0+unZ*rBelt,y0=bY+dy*u0+unY*rBelt;
    const z1=bZ+dx*u1+unZ*rBelt,y1=bY+dy*u1+unY*rBelt;
    const shade=((i+Math.floor(beltPhase*N))%2)?BELT:[32,36,40];
    addQuad(f,[[-bw,y0,z0],[bw,y0,z0],[bw,y1,z1],[-bw,y1,z1]],shade,{n:beltN,spec:.08,two:true,stroke:'rgba(255,255,255,.04)'});
    addQuad(f,[[-bw,bY+dy*u0-unY*rBelt,bZ+dx*u0-unZ*rBelt],
               [bw,bY+dy*u0-unY*rBelt,bZ+dx*u0-unZ*rBelt],
               [bw,bY+dy*u1-unY*rBelt,bZ+dx*u1-unZ*rBelt],
               [-bw,bY+dy*u1-unY*rBelt,bZ+dx*u1-unZ*rBelt]],[26,30,34],{n:beltNB,two:true});
  }
  // Curved belt wraps 180 deg around BOTH the top and bottom green rollers
  const segArc=10;
  for(const [rz0,ry0,aStart] of [[tZ,tY,nAng],[bZ,bY,nAng+Math.PI]]){
    for(let i=0;i<segArc;i++){
      const a0=aStart+i/segArc*Math.PI,a1=aStart+(i+1)/segArc*Math.PI,am=(a0+a1)/2;
      const p0=[-bw,ry0+Math.sin(a0)*rBelt,rz0+Math.cos(a0)*rBelt];
      const p1=[ bw,ry0+Math.sin(a0)*rBelt,rz0+Math.cos(a0)*rBelt];
      const p2=[ bw,ry0+Math.sin(a1)*rBelt,rz0+Math.cos(a1)*rBelt];
      const p3=[-bw,ry0+Math.sin(a1)*rBelt,rz0+Math.cos(a1)*rBelt];
      const shade=((i+Math.floor(beltPhase*segArc*2))%2)?BELT:[30,34,38];
      addQuad(f,[p0,p1,p2,p3],shade,{n:[0,Math.sin(am),Math.cos(am)],spec:.10,two:true,stroke:'rgba(255,255,255,.04)'});
    }
  }
  // Helper mapping loop distance s -> {z,y,nz,ny,tz,ty} across all 4 belt segments
  const beltPt=s=>{
    if(s<L)return{z:bZ+utZ*s+unZ*rBelt,y:bY+utY*s+unY*rBelt,nz:unZ,ny:unY,tz:utZ,ty:utY};
    s-=L;
    if(s<arc){const a=nAng+s/rBelt,nz=Math.cos(a),ny=Math.sin(a);return{z:tZ+nz*rBelt,y:tY+ny*rBelt,nz,ny,tz:-ny,ty:nz};}
    s-=arc;
    if(s<L)return{z:tZ-utZ*s-unZ*rBelt,y:tY-utY*s-unY*rBelt,nz:-unZ,ny:-unY,tz:-utZ,ty:-utY};
    s-=L;
    const a=nAng+Math.PI+s/rBelt,nz=Math.cos(a),ny=Math.sin(a);
    return{z:bZ+nz*rBelt,y:bY+ny*rBelt,nz,ny,tz:-ny,ty:nz};
  };
  // 14 raised grip cleats rolling continuously up the slope & over the top green pipe
  const nCleats=14,cw=bw*0.96,ch=0.022,ct=0.032;
  for(let k=0;k<nCleats;k++){
    const pt=beltPt(((k/nCleats+beltPhase)%1)*loopLen);
    const zc=pt.z+pt.nz*ch,yc=pt.y+pt.ny*ch;
    addQuad(f,[[-cw,yc-pt.ty*ct,zc-pt.tz*ct],[cw,yc-pt.ty*ct,zc-pt.tz*ct],
               [cw,yc+pt.ty*ct,zc+pt.tz*ct],[-cw,yc+pt.ty*ct,zc+pt.tz*ct]],
            [78,86,94],{n:[0,pt.ny,pt.nz],two:true,bias:.06,stroke:'rgba(255,255,255,.08)'});
  }

  // Dual face-to-face white cylindrical motor housings at the top roller
  for(const s of [-1,1]){
    addCyl(f,[s*1.36,tY,tZ],0.195,0.54,'x',WHITE3D,14,{spec:.36,stroke:'rgba(18,32,38,.18)'});
    addCyl(f,[s*1.65,tY,tZ],0.06,0.06,'x',DARK,10);
    addBox(f,[s*1.58,tY-0.36,tZ+0.05],[0.03,0.52,0.03],RED);
    addBox(f,[s*1.54,tY-0.38,tZ+0.09],[0.03,0.56,0.03],DARK);
  }

  // 4. Square perforated white 3D-printed trash box directly behind the top of the ramp
  const bx=0.76,bz0=-0.94,bz1=0.58,by0=0.61,by1=1.38,wt=0.065;
  addBox(f,[0,by0+0.02,(bz0+bz1)/2],[bx*2,0.04,bz1-bz0],BIN_IN);
  addBox(f,[0,(by0+by1)/2,bz1-wt/2],[bx*2,by1-by0,wt],BIN,{spec:.20,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[0,(by0+by1)/2,bz0+wt/2],[bx*2,by1-by0,wt],BIN,{spec:.20,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[-bx+wt/2,(by0+by1)/2,(bz0+bz1)/2],[wt,by1-by0,bz1-bz0],BIN,{spec:.20,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[bx-wt/2,(by0+by1)/2,(bz0+bz1)/2],[wt,by1-by0,bz1-bz0],BIN,{spec:.20,stroke:'rgba(18,32,38,.18)'});
  const holeCol=[74,90,94];
  for(const rowY of [0.80,0.99,1.18]){
    for(let i=-3;i<=3;i++){
      const hz=-0.18+i*0.18;
      for(const s of [-1,1]){
        const hx=s*(bx+0.005);
        addQuad(f,[[hx,rowY-0.045,hz],[hx,rowY,hz+0.045],[hx,rowY+0.045,hz],[hx,rowY,hz-0.045]],holeCol,{n:[s,0,0],two:true,bias:.08});
      }
      const hx2=i*0.18,hz2=bz0-0.005;
      addQuad(f,[[hx2-0.045,rowY,hz2],[hx2,rowY+0.045,hz2],[hx2+0.045,rowY,hz2],[hx2,rowY-0.045,hz2]],holeCol,{n:[0,0,-1],two:true,bias:.08});
    }
  }
  // Stacked 3D trash pieces piling up inside the square box (bottles, cans, crumpled paper, wrappers)
  const TRASH=[
    [0,-0.34,0.74,-0.52, 0.4, 0.0,[96,192,218]],
    [1, 0.30,0.73,-0.46,-0.5, 0.1,[216,72,56]],
    [2,-0.02,0.75, 0.08, 0.8, 0.2,[232,226,210]],
    [0, 0.28,0.75, 0.16, 1.3, 0.0,[134,204,174]],
    [2,-0.38,0.74, 0.22,-0.3, 0.4,[236,184,78]],
    [1,-0.08,0.76,-0.30, 0.9, 0.0,[198,208,212]],
    [2, 0.38,0.92,-0.16, 0.2, 0.3,[240,235,220]],
    [0,-0.22,0.95,-0.12,-0.9, 0.15,[88,184,216]],
    [1, 0.08,0.95,-0.58, 0.6, 0.1,[68,166,110]],
    [2,-0.36,0.96, 0.18, 1.1, 0.5,[232,108,74]],
    [2, 0.20,0.96, 0.22,-0.4, 0.2,[224,220,208]],
    [0, 0.04,1.12,-0.18, 0.3, 0.12,[112,202,224]],
    [1,-0.30,1.13,-0.40, 1.2, 0.05,[222,78,62]],
    [2, 0.32,1.14,-0.04,-0.8, 0.4,[238,192,84]],
    [0,-0.12,1.28, 0.10,-0.5, 0.18,[126,212,184]],
    [2, 0.16,1.30,-0.26, 0.7, 0.3,[242,238,228]]
  ];
  const nTrash=fill<=0?0:Math.min(TRASH.length,Math.max(1,Math.round(TRASH.length*clamp(fill,0,100)/100)));
  for(let i=0;i<nTrash;i++){
    const [tp,tx,ty,tz,ywT,ptT,tc]=TRASH[i];
    if(tp===0){
      addCyl(f,[tx,ty,tz],0.095,0.34,'z',tc,8,{spec:.50,stroke:'rgba(0,0,0,.18)'});
      const cp=ry([0,0,0.20],ywT);
      addBox(f,[tx+cp[0],ty,tz+cp[2]],[0.09,0.09,0.08],[242,246,246],{yaw:ywT});
    }else if(tp===1){
      addCyl(f,[tx,ty,tz],0.085,0.23,'x',tc,8,{spec:.55,capCol:[204,212,216],stroke:'rgba(0,0,0,.2)'});
    }else{
      addBox(f,[tx,ty,tz],[0.20,0.16,0.18],tc,{yaw:ywT,pitch:ptT,spec:.10,stroke:'rgba(0,0,0,.16)'});
    }
  }

  // Ultrasonic sensor holder: narrow rear arm + lengthwise inline rectangular cage pointing DOWN (per sketch)
  addBox(f,[0,1.40,-0.91],[0.22,0.08,0.10],WHITE3D,{spec:.25,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[0,1.48,-0.72],[0.16,0.055,0.44],WHITE3D,{spec:.28,stroke:'rgba(18,32,38,.20)'});
  // Lengthwise rectangular white cage (0.26 wide x 0.52 long along Z, open bottom)
  addBox(f,[0,1.55,-0.24],[0.26,0.035,0.52],WHITE3D,{spec:.26,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[-0.125,1.46,-0.24],[0.03,0.16,0.52],WHITE3D,{spec:.22,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[ 0.125,1.46,-0.24],[0.03,0.16,0.52],WHITE3D,{spec:.22,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[0,1.46,-0.49],[0.26,0.16,0.03],WHITE3D,{spec:.22,stroke:'rgba(18,32,38,.18)'});
  addBox(f,[0,1.46, 0.01],[0.26,0.16,0.03],WHITE3D,{spec:.22,stroke:'rgba(18,32,38,.18)'});
  // Lengthwise blue HC-SR04 PCB + two transducers lined up front-to-back pointing DOWN
  addBox(f,[0,1.51,-0.24],[0.18,0.035,0.42],PCB,{spec:.20});
  for(const tz of [-0.35,-0.13]){
    addCyl(f,[0,1.43,tz],0.065,0.10,'y',[208,218,222],14,{spec:.72,capCol:[148,162,168],stroke:'none'});
  }

  // 5. White cylindrical electronics housing behind square box
  addCyl(f,[0,1.00,-1.96],0.50,0.78,'y',CYL,18,{spec:.22,open:true,two:true,stroke:'rgba(32,50,56,.14)'});
  addCyl(f,[0,0.68,-1.96],0.47,0.06,'y',[26,38,44],14);
  addBox(f,[0.16,1.34,-1.94],[0.24,0.20,0.16],PCB,{yaw:.25,spec:.2});
  addBox(f,[-0.20,1.32,-1.90],[0.22,0.16,0.18],[32,42,48],{yaw:-.3,spec:.2});

  // 6. Raised ESP32-CAM mast at the FAR BACK edge, tilted down to clear cylinder, box & ramp
  const camPitch=0.26;
  addBox(f,[0,0.63,-3.14],[0.42,0.05,0.32],PLATE,{spec:.20});
  addBox(f,[0,0.88,-3.02],[0.10,0.48,0.22],DARK,{spec:.20,stroke:'rgba(255,255,255,.05)'});
  addBox(f,[0,1.71,-3.14],[0.11,2.16,0.11],DARK,{spec:.22,stroke:'rgba(255,255,255,.06)'});
  const hc=[0,2.86,-3.14];
  const lensOff=rx([0,0,0.20],camPitch);
  const dotOff=rx([0,0.02,0.236],camPitch);
  addBox(f,hc,[0.42,0.24,0.32],[240,244,244],{pitch:camPitch,spec:.32,stroke:'rgba(10,24,30,.24)'});
  addBox(f,[hc[0]+lensOff[0],hc[1]+lensOff[1],hc[2]+lensOff[2]],[0.15,0.15,0.10],[12,18,22],{pitch:camPitch,spec:.8});
  addBox(f,[hc[0]+dotOff[0],hc[1]+dotOff[1],hc[2]+dotOff[2]],[0.07,0.07,0.03],[232,76,30],{pitch:camPitch,bias:.08});

  // 7. Rear 3D-printed white spoked paddle wheels
  addWheel(f,-1.70,0.12,-3.55,-1,wheelL);
  addWheel(f, 1.70,0.12,-3.55, 1,wheelR);

  return f;
}

function drawBoat(g,W,H,att,az,tilt,opt={}){
  const time=opt.time??0,fill=opt.fill??0,belt=opt.belt??0,wL=opt.wL??0,wR=opt.wR??0,dir=opt.dir??'s';
  g.clearRect(0,0,W,H);

  // Daylight sunlit river water backdrop
  const sky=g.createLinearGradient(0,0,0,H);
  sky.addColorStop(0,'#dce8eb');
  sky.addColorStop(0.28,'#8dbbc6');
  sky.addColorStop(0.46,'#2b7788');
  sky.addColorStop(0.76,'#185564');
  sky.addColorStop(1,'#0f3e4b');
  g.fillStyle=sky;
  g.fillRect(0,0,W,H);

  const dist=opt.dist??13.2,F=Math.min(W,H)*(opt.fov??1.52),cx=W/2,cy=H*(opt.cy??0.53);
  const V=p=>rx(ry(p,az*R),-tilt*R);
  const M=p=>V(ry(rx(rz(p,-att.roll*R),-att.pitch*R),att.yaw*R));
  const P=p=>{const z=p[2]+dist;if(z<0.5)return[cx,cy];return[cx+F*p[0]/z,cy-F*p[1]/z];};
  const WY=-0.10;

  // Water basin disc
  g.beginPath();
  for(let i=0;i<=64;i++){
    const a=i/64*2*Math.PI,q=P(V([Math.sin(a)*8.6,WY,Math.cos(a)*8.6]));
    i?g.lineTo(q[0],q[1]):g.moveTo(q[0],q[1]);
  }
  const wg=g.createRadialGradient(cx,cy+H*0.02,W*0.04,cx,cy+H*0.04,Math.max(W,H)*0.72);
  wg.addColorStop(0,'rgba(82,172,188,0.48)');
  wg.addColorStop(0.55,'rgba(24,104,122,0.42)');
  wg.addColorStop(1,'rgba(12,56,68,0.12)');
  g.fillStyle=wg;g.fill();

  // Crisp sunlit wave surface lines
  const span=7.6,step=0.95;
  g.lineWidth=Math.max(0.8,W*0.0020);
  for(let gx=-span;gx<=span;gx+=step){
    g.beginPath();let first=true;
    for(let gz=-span;gz<=span;gz+=0.65){
      const wy=WY+Math.sin(gx*0.9+time*1.7)*0.055+Math.cos(gz*0.85+time*1.35)*0.055;
      if(Math.hypot(gx,gz)>7.8){first=true;continue;}
      const q=P(V([gx,wy,gz]));
      if(first){g.moveTo(q[0],q[1]);first=false;}else g.lineTo(q[0],q[1]);
    }
    g.strokeStyle='rgba(232,248,250,0.22)';g.stroke();
  }
  for(let gz=-span;gz<=span;gz+=step){
    g.beginPath();let first=true;
    for(let gx=-span;gx<=span;gx+=0.65){
      const wy=WY+Math.sin(gx*0.9+time*1.7)*0.055+Math.cos(gz*0.85+time*1.35)*0.055;
      if(Math.hypot(gx,gz)>7.8){first=true;continue;}
      const q=P(V([gx,wy,gz]));
      if(first){g.moveTo(q[0],q[1]);first=false;}else g.lineTo(q[0],q[1]);
    }
    g.strokeStyle='rgba(232,248,250,0.22)';g.stroke();
  }

  // Concentric radiating ripples
  for(let k=0;k<3;k++){
    const rp=(time*0.38+k/3)%1,rr=3.6+rp*4.0;
    g.beginPath();
    for(let i=0;i<=56;i++){
      const a=i/56*2*Math.PI,q=P(V([Math.sin(a)*rr,WY+0.01,Math.cos(a)*rr]));
      i?g.lineTo(q[0],q[1]):g.moveTo(q[0],q[1]);
    }
    g.strokeStyle='rgba(255,255,255,'+((1-rp)*0.30).toFixed(3)+')';
    g.lineWidth=Math.max(0.8,W*0.0022);g.stroke();
  }

  // Dark pontoon contact shadows on water
  const drawShadow=(sx,sz,rxw,rzw,al)=>{
    g.beginPath();
    for(let i=0;i<=28;i++){
      const a=i/28*2*Math.PI;
      const wp=ry([sx+Math.cos(a)*rxw,0,sz+Math.sin(a)*rzw],att.yaw*R);
      const q=P(V([wp[0],WY+0.015,wp[2]]));
      i?g.lineTo(q[0],q[1]):g.moveTo(q[0],q[1]);
    }
    g.fillStyle='rgba(5,24,32,'+al+')';g.fill();
  };
  drawShadow(-1.68,0.20,0.74,3.72,0.44);
  drawShadow( 1.68,0.20,0.74,3.72,0.44);
  drawShadow( 0.00,1.65,1.05,1.80,0.20);

  // Subtle compass ring + signal-orange North tick
  g.lineWidth=Math.max(1,W*0.0024);
  g.beginPath();
  for(let i=0;i<=64;i++){
    const a=i/64*2*Math.PI,q=P(V([Math.sin(a)*5.9,WY+0.02,Math.cos(a)*5.9]));
    i?g.lineTo(q[0],q[1]):g.moveTo(q[0],q[1]);
  }
  g.strokeStyle='rgba(255,255,255,0.26)';g.stroke();
  const n1=P(V([0,WY+0.02,5.9])),n2=P(V([0,WY+0.02,6.85]));
  g.strokeStyle='#e84c1e';g.lineWidth=Math.max(2,W*0.005);
  g.beginPath();g.moveTo(n1[0],n1[1]);g.lineTo(n2[0],n2[1]);g.stroke();

  // White foam wake trails behind paddle wheels while driving
  if(dir!=='s'){
    const backSign=dir==='b'?1:-1;
    for(const s of [-1,1]){
      const spinDir=(dir==='l')?s:(dir==='r'?-s:backSign);
      for(let j=0;j<6;j++){
        const ph=(time*2.2+j/6)%1;
        const lz=-3.65+spinDir*(0.2+ph*2.6);
        const lx=s*1.70+Math.sin(ph*8+s)*0.16;
        const wp=ry([lx,0,lz],att.yaw*R);
        const q=P(V([wp[0],WY+0.03,wp[2]]));
        const rad=Math.max(1.5,(0.12+ph*0.24)*F/16);
        g.fillStyle='rgba(255,255,255,'+((1-ph)*0.55).toFixed(3)+')';
        g.beginPath();g.ellipse(q[0],q[1],rad*1.6,rad*0.75,0,0,Math.PI*2);g.fill();
      }
    }
  }

  // Sunlit sparkling glints on water
  for(let i=0;i<14;i++){
    const ang=i*2.399+time*0.07,rad=2.4+(i%5)*1.05;
    const tw=Math.max(0,Math.sin(time*2.5+i*1.9));
    if(tw<0.58)continue;
    const q=P(V([Math.cos(ang)*rad,WY+0.025,Math.sin(ang)*rad]));
    const r=(tw-0.58)*Math.max(2,W*0.0075);
    g.fillStyle='rgba(255,255,255,'+(tw*0.78).toFixed(2)+')';
    g.beginPath();g.arc(q[0],q[1],r,0,Math.PI*2);g.fill();
  }

  // Two-light daylight shading + Blinn-Phong specular + painter sort
  const keyL=norm([-0.42,0.84,-0.52]);
  const rimL=norm([0.65,0.32,0.72]);
  const faces=opt.faces??buildBoatFaces(fill,belt,wL,wR);
  const drawList=[];
  for(const fc of faces){
    const p=fc.p.map(M);
    let n=norm(M(fc.n));
    let mx=0,my=0,mz=0;
    for(const q of p){mx+=q[0];my+=q[1];mz+=q[2];}
    mx/=p.length;my/=p.length;mz/=p.length;
    const viewDir=norm([-mx,-my,-(mz+dist)]);
    if(dot(n,viewDir)<0){
      if(!fc.two)continue;
      n=[-n[0],-n[1],-n[2]];
    }
    const ndl=Math.max(0,dot(n,keyL));
    const rim=Math.max(0,dot(n,rimL))*0.20;
    const amb=0.44+0.48*ndl+rim;
    let sp=0;
    if(fc.spec){
      const hv=norm([keyL[0]+viewDir[0],keyL[1]+viewDir[1],keyL[2]+viewDir[2]]);
      sp=Math.pow(Math.max(0,dot(n,hv)),22)*fc.spec*125;
    }
    const r=clamp((fc.c[0]*amb+sp)|0,0,255);
    const gr=clamp((fc.c[1]*amb+sp+rim*10)|0,0,255);
    const b=clamp((fc.c[2]*amb+sp+rim*14)|0,0,255);
    drawList.push({
      z:mz-(fc.bias??0),
      pts:p.map(P),
      col:fc.a<1?'rgba('+r+','+gr+','+b+','+fc.a+')':'rgb('+r+','+gr+','+b+')',
      stroke:fc.stroke??'rgba(10,20,24,.18)',
      lw:fc.lw??Math.max(0.5,W*0.0013)
    });
  }
  drawList.sort((a,b)=>b.z-a.z);
  for(const f of drawList){
    g.beginPath();
    f.pts.forEach((q,i)=>i?g.lineTo(q[0],q[1]):g.moveTo(q[0],q[1]));
    g.closePath();
    g.fillStyle=f.col;g.fill();
    if(f.stroke==='none'){
      g.strokeStyle=f.col;g.lineWidth=0.7;g.stroke();
    }else{
      g.strokeStyle=f.stroke;g.lineWidth=f.lw;g.stroke();
    }
  }
}
/*3D-END*/

// ---- illustrated trash pile inside the 2D square perforated box SVG ----
const TRASH_2D=[
  '<g transform="translate(26,112) rotate(-14)"><rect x="-11" y="-6" width="22" height="12" rx="4" fill="#68bdd4" stroke="#12181a" stroke-width="1"/><rect x="11" y="-3" width="4" height="6" rx="1" fill="#ffffff"/><rect x="-4" y="-6" width="7" height="12" fill="#2c8aa3" opacity=".45"/></g>',
  '<g transform="translate(55,113) rotate(8)"><rect x="-9" y="-7" width="18" height="14" rx="2" fill="#d94e3b" stroke="#12181a" stroke-width="1"/><rect x="-9" y="-7" width="18" height="3" fill="#cfd6d6"/></g>',
  '<g transform="translate(83,113) rotate(-6)"><polygon points="-11,6 -7,-7 6,-9 12,-2 9,8" fill="#e6dfd0" stroke="#12181a" stroke-width="1"/><path d="M-4,-2 L4,2 M-2,4 L5,-4" stroke="#a69e8a" stroke-width="1"/></g>',
  '<g transform="translate(99,112) rotate(18)"><circle r="6" fill="#e84c1e" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(40,100) rotate(12)"><rect x="-10" y="-6" width="20" height="12" rx="2" fill="#c3ced0" stroke="#12181a" stroke-width="1"/><line x1="-10" y1="0" x2="10" y2="0" stroke="#78868a" stroke-width="1"/></g>',
  '<g transform="translate(68,99) rotate(-18)"><rect x="-11" y="-5" width="22" height="10" rx="4" fill="#7ec2a5" stroke="#12181a" stroke-width="1"/><rect x="-15" y="-2.5" width="4" height="5" rx="1" fill="#ffffff"/></g>',
  '<g transform="translate(22,98) rotate(22)"><polygon points="-8,5 -6,-6 7,-5 9,6" fill="#e6b84c" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(95,97) rotate(-12)"><rect x="-8" y="-7" width="16" height="14" rx="2" fill="#3a9c6d" stroke="#12181a" stroke-width="1"/><rect x="-8" y="-7" width="16" height="3" fill="#d9e6e0"/></g>',
  '<g transform="translate(29,85) rotate(-8)"><polygon points="-10,6 -8,-7 5,-8 11,0 7,8" fill="#ece6d8" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(56,84) rotate(10)"><rect x="-12" y="-6" width="24" height="12" rx="4" fill="#59b1ce" stroke="#12181a" stroke-width="1"/><rect x="12" y="-3" width="4" height="6" rx="1" fill="#ffffff"/><rect x="-5" y="-6" width="8" height="12" fill="#e84c1e" opacity=".45"/></g>',
  '<g transform="translate(86,84) rotate(16)"><rect x="-9" y="-6" width="18" height="12" rx="2" fill="#cf4a3e" stroke="#12181a" stroke-width="1"/><rect x="-9" y="-6" width="18" height="2.5" fill="#d4dcdc"/></g>',
  '<g transform="translate(42,71) rotate(-15)"><rect x="-10" y="-6" width="20" height="12" rx="3" fill="#e5b94e" stroke="#12181a" stroke-width="1"/><path d="M-6,-2 L6,2" stroke="#9e741c" stroke-width="1"/></g>',
  '<g transform="translate(72,70) rotate(9)"><polygon points="-11,7 -9,-6 4,-9 12,-1 8,8" fill="#e3dccb" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(97,68) rotate(-20)"><circle r="6.5" fill="#0c7c66" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(21,69) rotate(14)"><rect x="-8" y="-6" width="16" height="12" rx="2" fill="#c7d2d4" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(34,57) rotate(11)"><rect x="-11" y="-5" width="22" height="10" rx="4" fill="#82c4a6" stroke="#12181a" stroke-width="1"/><rect x="-15" y="-2.5" width="4" height="5" rx="1" fill="#ffffff"/></g>',
  '<g transform="translate(65,55) rotate(-10)"><rect x="-9" y="-7" width="18" height="14" rx="2" fill="#d94e3b" stroke="#12181a" stroke-width="1"/><rect x="-9" y="-7" width="18" height="3" fill="#d8dfdf"/></g>',
  '<g transform="translate(91,56) rotate(8)"><polygon points="-9,5 -7,-7 6,-6 10,5" fill="#dd8364" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(26,43) rotate(-12)"><polygon points="-10,6 -7,-7 8,-6 10,6" fill="#e8e1d2" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(56,42) rotate(6)"><rect x="-12" y="-6" width="24" height="12" rx="4" fill="#68bdd4" stroke="#12181a" stroke-width="1"/><rect x="12" y="-3" width="4" height="6" rx="1" fill="#ffffff"/></g>',
  '<g transform="translate(86,42) rotate(-16)"><rect x="-9" y="-6" width="18" height="12" rx="2" fill="#3a9c6d" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(38,29) rotate(14)"><rect x="-10" y="-6" width="20" height="12" rx="3" fill="#e6b84c" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(68,28) rotate(-8)"><polygon points="-11,6 -8,-7 5,-8 12,1 8,7" fill="#ebe4d5" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(94,27) rotate(10)"><circle r="6" fill="#e84c1e" stroke="#12181a" stroke-width="1"/></g>',
  '<g transform="translate(22,26) rotate(-15)"><rect x="-8" y="-5" width="16" height="10" rx="3" fill="#70c4d9" stroke="#12181a" stroke-width="1"/></g>'
];

let lastTrashShown=-1;
/** Render stacked trash SVG only when visible item count changes. */
function renderTrashSvg(fill){
  const pct=clamp(fill<0?0:fill,0,100);
  const show=pct<=0?0:Math.min(TRASH_2D.length,Math.max(1,Math.round(TRASH_2D.length*pct/100)));
  if(show!==lastTrashShown){
    $('trashSvg').innerHTML=TRASH_2D.slice(0,show).join('');
    lastTrashShown=show;
  }
  const ly=122-108*pct/100;
  const fullAt=S?.ta??100,nearAt=S?.tr??75;
  const col=pct>=fullAt?'#e84c1e':pct>=nearAt?'#c97a00':'#0c7c66';
  const tl=$('trashLine');
  tl.setAttribute('y1',ly);tl.setAttribute('y2',ly);tl.setAttribute('stroke',col);
  tl.setAttribute('opacity',pct>0?'0.9':'0');
  const tg=$('trashGlow');
  tg.setAttribute('y',ly);tg.setAttribute('height',122-ly);
  tg.setAttribute('fill',pct>=fullAt?'rgba(232,76,30,.12)':pct>=nearAt?'rgba(201,122,0,.10)':'rgba(12,124,102,.07)');
}

// ---- state ----
let S=null,fails=0,busy=false,camOn=false,alarmWas=0,alertTimer=0,audio=null,muted=false;
let beltPhase=0,wheelL=0,wheelR=0,viewAz=134,viewTilt=22,drag=null,toastT=0;
const cur={roll:0,pitch:0,yaw:0};

/** Fetch with AbortController timeout so polling never stalls. */
async function fetchT(url,ms=1000){
  const ctrl=new AbortController();
  const timer=setTimeout(()=>ctrl.abort(),ms);
  try{return await fetch(url,{cache:'no-store',signal:ctrl.signal});}
  finally{clearTimeout(timer);}
}
function toast(msg){
  const e=$('toast');
  e.textContent=msg;
  e.classList.add('show');
  clearTimeout(toastT);
  toastT=setTimeout(()=>e.classList.remove('show'),2500);
}
async function api(path){
  try{
    const r=await fetchT(path,2500);
    if(!r.ok){
      toast(await r.text());
      poll();
      return;
    }
    S=await r.json();
    fails=0;
    render();
  }catch{
    toast('No response from boat');
    if(++fails>=3)linkDown();
  }
}
async function poll(){
  if(busy)return;
  busy=true;
  try{
    const r=await fetchT('/api/status',2500);
    if(!r.ok)throw new Error('HTTP '+r.status);
    S=await r.json();
    fails=0;
    render();
  }catch{
    if(++fails>=3)linkDown();
  }finally{
    busy=false;
  }
}
setInterval(poll,700);poll();

function setInd(id,cls,txt){const e=$(id);e.className='ind '+cls;e.textContent=txt;}
function linkDown(){
  document.body.classList.add('offline');
  setInd('pLink','bad','Offline');
}

// ---- alerts ----
function arm(){
  try{
    audio=audio??new (window.AudioContext??window.webkitAudioContext)();
    if(audio.state==='suspended')audio.resume();
  }catch{}
  try{if(window.isSecureContext&&'Notification' in window&&Notification.permission==='default')Notification.requestPermission();}catch{}
}
document.addEventListener('pointerdown',arm);
document.addEventListener('keydown',arm);
function beep(){
  if(muted)return;
  arm();
  if(!audio)return;
  try{
    const t=audio.currentTime;
    for(const off of [0,0.24]){
      const o=audio.createOscillator(),g=audio.createGain();
      o.type='square';o.frequency.value=1950;
      g.gain.setValueAtTime(0.001,t+off);
      g.gain.linearRampToValueAtTime(0.14,t+off+0.015);
      g.gain.setValueAtTime(0.14,t+off+0.14);
      g.gain.exponentialRampToValueAtTime(0.001,t+off+0.17);
      o.connect(g);g.connect(audio.destination);
      o.start(t+off);o.stop(t+off+0.18);
    }
  }catch{}
}
function ping(){if(!muted&&navigator.vibrate)navigator.vibrate([220,100,220]);beep();}
function alarmOn(){
  muted=false;$('muteBtn').textContent='Mute';
  $('alert').hidden=false;ping();
  clearInterval(alertTimer);alertTimer=setInterval(ping,1800);
  try{if(window.isSecureContext&&'Notification' in window&&Notification.permission==='granted')
    new Notification('ECOnova',{body:'Trash box 100% full — ramp stopped'});}catch{}
}
function alarmOff(){$('alert').hidden=true;clearInterval(alertTimer);muted=false;$('muteBtn').textContent='Mute';}
$('muteBtn').onclick=()=>{
  muted=!muted;
  $('muteBtn').textContent=muted?'Unmute':'Mute';
  if(!muted&&S?.alarm)beep();
};

function syncPair(idA,labA,idB,labB,v){
  const a=$(idA),b=$(idB),now=Date.now();
  if(now-(+(a.dataset.u??0))>1500&&now-(+(b.dataset.u??0))>1500){a.value=v;b.value=v;}
  $(labA).textContent=a.value+'%';
  $(labB).textContent=b.value+'%';
}

// ---- render ----
function render(){
  const s=S;
  if(!s)return;
  document.body.classList.remove('offline');
  setInd('pLink','ok','Online');
  setInd('pImu',s.imu?'ok':'warn',s.imu?'IMU':'IMU missing');

  const have=s.fill>=0;
  const pctNum=have?Math.round(s.fill):0;
  const isNear=have&&!s.alarm&&s.fill>=s.tr;
  const tc=$('tankCard');
  tc.classList.toggle('is-full',!!s.alarm);
  tc.classList.toggle('is-near',isNear);
  $('pct').textContent=have?pctNum:'--';
  renderTrashSvg(have?s.fill:0);
  $('ticks').innerHTML=[s.tr,s.ta].map(v=>{
    const yy=122-108*v/100;
    return '<line x1="110" x2="117" y1="'+yy+'" y2="'+yy+'"/><text x="119" y="'+(yy+3)+'" stroke="none">'+v+'</text>';
  }).join('');
  let msg='Room for more';
  if(!s.sens)msg='Level sensor offline';
  else if(s.alarm)msg=s.lock?'Full — ramp stopped':'Full — lock off';
  else if(isNear)msg='Filling up';
  $('fillMsg').textContent=msg;
  $('distTxt').textContent=s.d>=0?s.d.toFixed(1)+' cm':'--';
  if(s.alarm&&!alarmWas)alarmOn();
  if(!s.alarm&&alarmWas)alarmOff();
  alarmWas=s.alarm;

  const badgeTxt=have?('Box '+pctNum+'%'):'Box --%';
  for(const id of ['camFillBadge','fsPct']){
    const el=$(id);
    el.textContent=badgeTxt;
    el.classList.toggle('full',!!s.alarm);
    el.classList.toggle('near',isNear);
  }
  if(s.cam)$('camAddr').textContent=s.cam+':81';

  document.querySelectorAll('[data-d]').forEach(b=>b.classList.toggle('on',b.dataset.d===s.dir&&s.dir!=='s'));
  syncPair('ps','psV','fsPs','fsPsV',s.ps);
  syncPair('rs','rsV','fsRs','fsRsV',s.rs);
  $('driveNote').textContent=s.dir==='s'?s.sp:'';
  const rampTxt=s.ramp?'Stop ramp':'Start ramp';
  for(const id of ['rampBtn','fsRampBtn']){
    const el=$(id);
    el.textContent=rampTxt;
    el.classList.toggle('run',!!s.ramp);
  }
  $('rampStateLbl').textContent=s.ramp?'Running':'Idle';
  $('rampNote').textContent=s.ramp?'':s.sr;
  if(document.activeElement!==$('lock'))$('lock').checked=!!s.lock;

  $('hYaw').textContent=s.imu?Math.round(((s.yaw%360)+360)%360)+'°':'--';
  $('hRoll').textContent=s.imu?s.roll.toFixed(0)+'°':'--';
  $('hPitch').textContent=s.imu?s.pitch.toFixed(0)+'°':'--';

  camStart();
  if($('cam').naturalWidth>0)$('camOff').hidden=true;
}

// ---- controls ----
document.querySelectorAll('[data-d]').forEach(b=>b.onclick=()=>api('/api/move?dir='+b.dataset.d));
const toggleRamp=()=>api('/api/ramp?on='+(S?.ramp?0:1));
$('rampBtn').onclick=toggleRamp;
$('fsRampBtn').onclick=toggleRamp;
$('lock').onchange=e=>api('/api/lock?on='+(e.target.checked?1:0));

function wireSpeedPair(idA,labA,idB,labB,key){
  let tm=0;
  const onIn=(src,other)=>{
    const v=clamp(Math.round(+src.value),0,100);
    const now=Date.now();
    src.dataset.u=now;other.dataset.u=now;
    src.value=v;other.value=v;
    $(labA).textContent=v+'%';$(labB).textContent=v+'%';
    clearTimeout(tm);tm=setTimeout(()=>api('/api/speed?'+key+'='+v),120);
  };
  $(idA).addEventListener('input',()=>onIn($(idA),$(idB)));
  $(idB).addEventListener('input',()=>onIn($(idB),$(idA)));
}
wireSpeedPair('ps','psV','fsPs','fsPsV','paddle');
wireSpeedPair('rs','rsV','fsRs','fsRsV','ramp');

// Fullscreen video control board
function enterCamFs(){
  const card=$('camCard');
  card.classList.add('fs');
  document.body.classList.add('lock-scroll');
  try{if(card.requestFullscreen&&!document.fullscreenElement)card.requestFullscreen().catch(()=>{});}catch{}
}
function exitCamFs(){
  const card=$('camCard');
  card.classList.remove('fs');
  document.body.classList.remove('lock-scroll');
  try{if(document.fullscreenElement===card)document.exitFullscreen().catch(()=>{});}catch{}
}
$('camFsBtn').onclick=enterCamFs;
$('camFsClose').onclick=exitCamFs;
document.addEventListener('fullscreenchange',()=>{
  if(!document.fullscreenElement&&$('camCard').classList.contains('fs'))exitCamFs();
});

// Keyboard shortcuts
const keyMap={ArrowUp:'f',KeyW:'f',ArrowDown:'b',KeyS:'b',ArrowLeft:'l',KeyA:'l',ArrowRight:'r',KeyD:'r',Space:'s'};
document.addEventListener('keydown',e=>{
  if(e.target?.tagName==='INPUT'||e.repeat)return;
  if(e.code==='Escape'){
    if($('camCard').classList.contains('fs'))exitCamFs();
    if(!$('modal').hidden)$('modal').hidden=true;
    return;
  }
  const d=keyMap[e.code];
  if(d){e.preventDefault();api('/api/move?dir='+d);}
});

// ---- camera stream ----
const cam=$('cam');
function camStart(){
  if(camOn||!S?.cam||document.hidden)return;
  camOn=true;
  cam.src='http://'+S.cam+':81/stream?'+Date.now();
}
cam.onload=()=>{$('camOff').hidden=true;};
cam.onerror=()=>{$('camOff').hidden=false;camOn=false;setTimeout(camStart,2500);};
document.addEventListener('visibilitychange',()=>{
  if(document.hidden){cam.removeAttribute('src');camOn=false;}else camStart();
});

// ---- 3D views ----
const hero=$('heroCv'),big=$('bigCv');
const hg=hero.getContext('2d'),bg=big.getContext('2d');
function fit(cv){
  const d=Math.min(window.devicePixelRatio??1,2),r=cv.getBoundingClientRect();
  if(!r.width||!r.height)return false;
  const w=Math.max(2,Math.round(r.width*d)),h=Math.max(2,Math.round(r.height*d));
  if(cv.width!==w||cv.height!==h){cv.width=w;cv.height=h;}
  return true;
}
let last=0;
function frame(ts){
  requestAnimationFrame(frame);
  if(ts-last<33||document.hidden)return;
  const dt=last?Math.min((ts-last)/1000,0.08):0.033;
  last=ts;
  const s=S??{};
  if(s.ramp)beltPhase=(beltPhase+dt*0.75*((s.rs??0)/100))%1;
  const wsp=dt*5.0*((s.ps??0)/100);
  if(s.dir==='f'){wheelL-=wsp;wheelR-=wsp;}
  else if(s.dir==='b'){wheelL+=wsp;wheelR+=wsp;}
  else if(s.dir==='l'){wheelL+=wsp;wheelR-=wsp;}
  else if(s.dir==='r'){wheelL-=wsp;wheelR+=wsp;}

  const tg={roll:s.roll??0,pitch:s.pitch??0,yaw:s.yaw??0};
  cur.roll+=(tg.roll-cur.roll)*.22;
  cur.pitch+=(tg.pitch-cur.pitch)*.22;
  cur.yaw+=((((tg.yaw-cur.yaw+540)%360)+360)%360-180)*.22;

  const opt={time:ts/1000,fill:(s.fill??0)>0?s.fill:0,belt:beltPhase,wL:wheelL,wR:wheelR,dir:s.dir??'s',dist:13.6,fov:1.56,cy:0.58};
  if(!$('camCard').classList.contains('fs')&&fit(hero))drawBoat(hg,hero.width,hero.height,cur,viewAz,viewTilt,opt);
  if(!$('modal').hidden&&fit(big)){
    drawBoat(bg,big.width,big.height,cur,viewAz,viewTilt,{...opt,dist:13.8,fov:1.52,cy:0.57});
    $('mRoll').textContent=Math.round(cur.roll)+'°';
    $('mPitch').textContent=Math.round(cur.pitch)+'°';
    $('mYaw').textContent=Math.round(((cur.yaw%360)+360)%360)+'°';
  }
}
requestAnimationFrame(frame);

// ---- modal & orbit ----
$('expandBtn').onclick=()=>{$('modal').hidden=false;};
$('closeM').onclick=()=>{$('modal').hidden=true;};
$('modal').addEventListener('click',e=>{if(e.target===$('modal'))$('modal').hidden=true;});
const resetYaw=()=>api('/api/yawreset');
$('zeroYaw').onclick=resetYaw;
$('zeroYawBtn').onclick=resetYaw;

function wireOrbit(cv){
  cv.addEventListener('pointerdown',e=>{drag=[e.clientX,e.clientY];cv.setPointerCapture(e.pointerId);});
  cv.addEventListener('pointermove',e=>{
    if(!drag)return;
    viewAz=(viewAz+(e.clientX-drag[0])*.5)%360;
    viewTilt=clamp(viewTilt+(e.clientY-drag[1])*.3,6,72);
    drag=[e.clientX,e.clientY];
  });
  cv.addEventListener('pointerup',()=>{drag=null;});
  cv.addEventListener('pointercancel',()=>{drag=null;});
}
wireOrbit(hero);
wireOrbit(big);
})();
</script>
</body>
</html>
)HTML";

// ---------- Motor control ----------
int pctToPwm(int pct) {
  return constrain((int)lroundf(pct * 255.0f / 100.0f), 0, 255);
}

void writePwm(Motor &m, int duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(m.en, duty);
#else
  ledcWrite(m.channel, duty);
#endif
}

void setupMotor(Motor &m) {
  pinMode(m.in1, OUTPUT);
  pinMode(m.in2, OUTPUT);
  digitalWrite(m.in1, LOW);
  digitalWrite(m.in2, LOW);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(m.en, PWM_FREQ, PWM_BITS);
#else
  ledcSetup(m.channel, PWM_FREQ, PWM_BITS);
  ledcAttachPin(m.en, m.channel);
#endif
  writePwm(m, 0);
}

// speed: -255 (reverse) to 255 (forward), 0 = stop
void setMotor(Motor &m, int speed) {
  speed = constrain(speed, -255, 255);
  if (m.invert) speed = -speed;
  digitalWrite(m.in1, speed > 0 ? HIGH : LOW);
  digitalWrite(m.in2, speed < 0 ? HIGH : LOW);
  writePwm(m, abs(speed));
}

// The only place that decides what the motors do
void updateMotors() {
  if (testMotor >= 0) {
    if (millis() - testStart >= TEST_MS) testMotor = -1;
    for (int i = 0; i < 4; i++) setMotor(*motors[i], i == testMotor ? 200 : 0);
    return;
  }
  if (millis() - lastBeat > LINK_TIMEOUT_MS) {   // connection lost
    if (driveCmd != 's' || rampOn) linkTimedOut = true;
    driveCmd = 's';
    rampOn = false;
  }
  if (sensorLock && (binFull || sensorFault)) rampOn = false;
  int drivePwm = pctToPwm(drivePct);
  int rampPwm  = pctToPwm(rampPct);
  int left = 0, right = 0;
  if (driveCmd == 'f') { left =  drivePwm; right =  drivePwm; }
  if (driveCmd == 'b') { left = -drivePwm; right = -drivePwm; }
  if (driveCmd == 'l') { left = -drivePwm; right =  drivePwm; }
  if (driveCmd == 'r') { left =  drivePwm; right = -drivePwm; }
  setMotor(leftPaddle, left);
  setMotor(rightPaddle, right);
  setMotor(rampA, rampOn ? rampPwm : 0);
  setMotor(rampB, rampOn ? rampPwm : 0);
}

// ---------- Trash box sensor ----------
void IRAM_ATTR echoISR() {
  if (digitalRead(ECHO_PIN)) {
    echoStart = micros();
    echoActive = true;
  } else if (echoActive) {
    echoWidth = micros() - echoStart;
    echoActive = false;
  }
}

void processReading(unsigned long width) {
  float cm = width * 0.01715f;
  if (cm < 2.0f || cm > 400.0f || EMPTY_DISTANCE_CM <= FULL_DISTANCE_CM) {
    if (++badReads >= 5) {
      sensorFault = true;
      sampleCount = 0;
      distanceCm = -1;
      fillPercent = -1;
    }
    return;
  }
  badReads = 0;
  samples[sampleIndex] = cm;
  sampleIndex = (sampleIndex + 1) % 5;
  if (sampleCount < 5) sampleCount++;
  if (sampleCount < 5) return;

  float sorted[5];                       // median ignores splashes
  for (int i = 0; i < 5; i++) {
    int j = i;
    while (j > 0 && sorted[j - 1] > samples[i]) { sorted[j] = sorted[j - 1]; j--; }
    sorted[j] = samples[i];
  }
  distanceCm = sorted[2];
  float pct = (EMPTY_DISTANCE_CM - distanceCm) * 100.0f / (EMPTY_DISTANCE_CM - FULL_DISTANCE_CM);
  fillPercent = constrain((int)lroundf(pct), 0, 100);
  sensorFault = false;

  fullHits  = fillPercent >= FULL_PERCENT  ? fullHits + 1  : 0;
  clearHits = fillPercent <= RESET_PERCENT ? clearHits + 1 : 0;
  if (fullHits >= 5)  binFull = true;
  if (clearHits >= 5) binFull = false;
}

void updateSensor() {
  if (millis() - lastPing >= 100) {
    lastPing = millis();
    noInterrupts();
    unsigned long width = echoWidth;
    echoWidth = 0;
    interrupts();
    processReading(width);               // result of the previous ping
    digitalWrite(TRIG_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIG_PIN, LOW);
  }
}

// ---------- Motion sensor (MPU6050 on I2C) ----------
const int MPU_SDA = 5, MPU_SCL = 15;     // wire the sensor SDA/SCL to these GPIOs
// Sensor flat, X toward the bow, Z up. If the 3D boat tilts the wrong way, change a sign to -1.
const float PITCH_SIGN = 1, ROLL_SIGN = 1, YAW_SIGN = 1;
uint8_t mpuAddr = 0x68;
float pitchDeg = 0, rollDeg = 0, yawDeg = 0, gyroBias[3] = {0, 0, 0};
bool mpuOk = false, i2cStarted = false;
int imuFails = 0;
unsigned long lastImuUs = 0, lastMpuTry = 0;

bool writeMpu(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool readMpu(float a[3], float g[3]) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom((int)mpuAddr, 14) != 14) return false;
  int16_t v[7];
  for (int i = 0; i < 7; i++) { int hi = Wire.read(); v[i] = (hi << 8) | Wire.read(); }
  for (int i = 0; i < 3; i++) { a[i] = v[i] / 16384.0f; g[i] = v[4 + i] / 131.0f; }
  return true;
}

bool readMpuByte(uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(mpuAddr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom((int)mpuAddr, 1) != 1) return false;
  val = Wire.read();
  return true;
}

void recoverI2cBus(int sda, int scl) {
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, OUTPUT);
  digitalWrite(scl, HIGH);
  for (int i = 0; i < 9; i++) {
    digitalWrite(scl, LOW);
    delayMicroseconds(10);
    digitalWrite(scl, HIGH);
    delayMicroseconds(10);
  }
  pinMode(sda, OUTPUT);
  digitalWrite(sda, LOW);
  delayMicroseconds(10);
  digitalWrite(scl, HIGH);
  delayMicroseconds(10);
  digitalWrite(sda, HIGH);
  pinMode(sda, INPUT_PULLUP);
  pinMode(scl, INPUT_PULLUP);
}

bool probeMpuOnPins(int sda, int scl, uint32_t clk) {
  if (i2cStarted) Wire.end();
  recoverI2cBus(sda, scl);
  Wire.begin(sda, scl);
  Wire.setTimeOut(50);
  Wire.setClock(clk);
  i2cStarted = true;
  delay(20);
  for (uint8_t addr : { (uint8_t)0x68, (uint8_t)0x69 }) {
    mpuAddr = addr;
    if (writeMpu(0x6B, 0x80)) {                // full device reset
      delay(80);
      if (!writeMpu(0x6B, 0x01)) continue;     // wake, PLL with X gyro
      delay(20);
      writeMpu(0x1A, 0x03);                    // DLPF ~44 Hz
      writeMpu(0x1B, 0x00);                    // gyro ±250 dps
      writeMpu(0x1C, 0x00);                    // accel ±2 g
      uint8_t who = 0;
      readMpuByte(0x75, who);
      Serial.printf("MPU6050 found at 0x%02X (SDA=%d SCL=%d %luHz WHO=0x%02X)\n",
                    mpuAddr, sda, scl, (unsigned long)clk, who);
      return true;
    }
  }
  return false;
}

const char* pinState(int p) {
  pinMode(p, INPUT_PULLDOWN); delay(2); int pd = digitalRead(p);
  pinMode(p, INPUT_PULLUP);   delay(2); int pu = digitalRead(p);
  if (pd == 1 && pu == 1) return "PULLUP";  // external pull-up resistor detected (connected to GY-521)
  if (pd == 0 && pu == 1) return "OPEN";    // floating / disconnected
  if (pd == 0 && pu == 0) return "LOW";     // shorted to GND or held low
  return "ODD";
}

// Finds the sensor at 0x68 or 0x69 (tolerates swapped SDA/SCL and slower wires),
// wakes it and measures the gyro offset (keep the boat still).
void startMpu() {
  lastMpuTry = millis();
  mpuOk = false;
  bool found = probeMpuOnPins(MPU_SDA, MPU_SCL, 100000)
            || probeMpuOnPins(MPU_SCL, MPU_SDA, 100000)
            || probeMpuOnPins(MPU_SDA, MPU_SCL, 50000)
            || probeMpuOnPins(MPU_SCL, MPU_SDA, 50000);
  if (!found) {
    // Release I2C, probe physical pin states, then restore default pins and scan
    if (i2cStarted) { Wire.end(); i2cStarted = false; }
    Serial.printf("Pins: G5=%s G15=%s | free G4=%s G17=%s G2=%s\n",
                  pinState(5), pinState(15), pinState(4), pinState(17), pinState(2));
    recoverI2cBus(MPU_SDA, MPU_SCL);
    Wire.begin(MPU_SDA, MPU_SCL);
    Wire.setTimeOut(50);
    Wire.setClock(100000);
    i2cStarted = true;
    Wire.beginTransmission(0x68); int e68 = Wire.endTransmission();
    Wire.beginTransmission(0x69); int e69 = Wire.endTransmission();
    Serial.printf("I2C err: 0x68=%d 0x69=%d\n", e68, e69);
    int any = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
      Wire.beginTransmission(addr);
      if (Wire.endTransmission() == 0) {
        Serial.printf("I2C device found at 0x%02X (SDA=%d SCL=%d)\n", addr, MPU_SDA, MPU_SCL);
        any++;
      }
    }
    if (!any) Serial.printf("MPU6050 not found on GPIO %d/%d\n", MPU_SDA, MPU_SCL);
    return;
  }
  float a[3] = {0, 0, 1}, g[3], sum[3] = {0, 0, 0};
  int n = 0;
  for (int i = 0; i < 60; i++) {
    if (readMpu(a, g)) { for (int k = 0; k < 3; k++) sum[k] += g[k]; n++; }
    if (i % 10 == 0) server.handleClient();
    delay(3);
  }
  if (n < 30) { Serial.println("MPU6050 readings failed"); return; }
  for (int k = 0; k < 3; k++) gyroBias[k] = sum[k] / n;
  pitchDeg = PITCH_SIGN * atan2(a[0], sqrt(a[1] * a[1] + a[2] * a[2])) * 57.2958f;
  rollDeg  = ROLL_SIGN  * atan2(a[1], a[2]) * 57.2958f;
  lastImuUs = micros();
  imuFails = 0;
  mpuOk = true;
}

// Gyro + accelerometer blend. Pitch and roll are stable; heading (yaw) slowly drifts.
void updateImu() {
  if (!mpuOk) {
    if (millis() - lastMpuTry > 3000) startMpu();
    return;
  }
  unsigned long nowUs = micros();
  if (nowUs - lastImuUs < 10000) return;
  float dt = (nowUs - lastImuUs) / 1e6f;
  lastImuUs = nowUs;
  if (dt <= 0.0f || dt > 0.1f) dt = 0.01f;           // guard against Wi-Fi loop stalls
  float a[3], g[3];
  if (!readMpu(a, g)) { if (++imuFails >= 50) mpuOk = false; return; }
  imuFails = 0;
  for (int k = 0; k < 3; k++) g[k] -= gyroBias[k];
  float accPitch = atan2(a[0], sqrt(a[1] * a[1] + a[2] * a[2])) * 57.2958f;
  float accRoll  = atan2(a[1], a[2]) * 57.2958f;
  pitchDeg = 0.98f * (pitchDeg + PITCH_SIGN * -g[1] * dt) + 0.02f * PITCH_SIGN * accPitch;
  rollDeg  = 0.98f * (rollDeg  + ROLL_SIGN  *  g[0] * dt) + 0.02f * ROLL_SIGN  * accRoll;
  if (fabsf(g[2]) > 0.3f) yawDeg += YAW_SIGN * -g[2] * dt;
  if (yawDeg > 180.0f)  yawDeg -= 360.0f;
  if (yawDeg < -180.0f) yawDeg += 360.0f;
}

// ---------- Web requests ----------
void touchLink() {
  lastBeat = millis();
  linkTimedOut = false;
}

void sendStatus() {
  const char* sp = linkTimedOut ? "Stopped after link timeout" : "";
  const char* sr = "";
  if (!rampOn) {
    if (sensorLock && binFull) sr = "Stopped: box is full";
    else if (sensorLock && sensorFault) sr = "Locked: waiting for HC-SR04";
  }
  char json[340];
  snprintf(json, sizeof(json),
           "{\"imu\":%s,\"roll\":%.1f,\"pitch\":%.1f,\"yaw\":%.1f,"
           "\"bm\":false,\"bv\":0.0,\"bs\":0,"
           "\"sens\":%s,\"d\":%.1f,\"fill\":%d,"
           "\"tr\":%d,\"ta\":%d,\"alarm\":%d,\"lock\":%d,"
           "\"dir\":\"%c\",\"ps\":%d,\"rs\":%d,\"ramp\":%d,"
           "\"sp\":\"%s\",\"sr\":\"%s\","
           "\"pan\":%d,\"cam\":\"%s\",\"up\":%lu}",
           mpuOk ? "true" : "false", rollDeg, pitchDeg, yawDeg,
           sensorFault ? "false" : "true", distanceCm, fillPercent,
           RESET_PERCENT, FULL_PERCENT, binFull ? 1 : 0, sensorLock ? 1 : 0,
           driveCmd, drivePct, rampPct, rampOn ? 1 : 0,
           sp, sr,
           panAngle, CAM_IP, (unsigned long)(millis() / 1000UL));
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleStatus() {
  touchLink();
  sendStatus();
}

void handleMove() {
  touchLink();
  String d = server.arg("dir");
  char c = d.length() ? (char)tolower(d[0]) : 's';
  if (c == 'f' || c == 'b' || c == 'l' || c == 'r' || c == 's') driveCmd = c;
  else driveCmd = 's';
  if (driveCmd == 's') testMotor = -1;
  updateMotors();
  sendStatus();
}

void handleSpeed() {
  touchLink();
  if (server.hasArg("paddle")) drivePct = constrain(server.arg("paddle").toInt(), 0, 100);
  if (server.hasArg("ramp"))   rampPct  = constrain(server.arg("ramp").toInt(),   0, 100);
  updateMotors();
  sendStatus();
}

void handleRamp() {
  touchLink();
  bool wantOn = server.arg("on") == "1";
  if (wantOn && sensorLock && binFull) {
    rampOn = false;
    updateMotors();
    server.send(409, "text/plain", "Box is full. Empty it or turn off the lock.");
    return;
  }
  if (wantOn && sensorLock && sensorFault) {
    rampOn = false;
    updateMotors();
    server.send(409, "text/plain", "Sensor not reading. Check the HC-SR04 or turn off the lock.");
    return;
  }
  rampOn = wantOn;
  updateMotors();
  sendStatus();
}

void handleLock() {
  touchLink();
  sensorLock = server.arg("on") == "1";
  updateMotors();
  sendStatus();
}

void handlePan() {
  touchLink();
  if (server.hasArg("a")) panAngle = constrain(server.arg("a").toInt(), 0, 180);
  sendStatus();
}

void handleYawReset() {
  touchLink();
  yawDeg = 0;                            // set the current direction as heading 0
  sendStatus();
}

void readSerialTest() {
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c >= '1' && c <= '4') { testMotor = c - '1'; testStart = millis(); }
  if (c == '0') testMotor = -1;
}

// ---------- Setup and loop ----------
void setup() {
  for (Motor* m : motors) setupMotor(*m);   // motors off first
  pinMode(TRIG_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);
  pinMode(ECHO_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(ECHO_PIN), echoISR, CHANGE);
  Serial.begin(115200);
  delay(80);                                // let GY-521 power settle
  startMpu();                               // keep the boat still briefly at power-on

  // channel 1, visible, up to 4 devices (phone + camera)
  WiFi.mode(WIFI_AP);
  WiFi.setSleep(false);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  if (!WiFi.softAP(WIFI_NAME, WIFI_PASS, 1, 0, 4)) Serial.println("Wi-Fi failed to start");
  esp_wifi_set_ps(WIFI_PS_NONE);
  WiFi.setTxPower(WIFI_POWER_19_5dBm);

  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/api/status",   handleStatus);
  server.on("/api/move",     handleMove);
  server.on("/api/speed",    handleSpeed);
  server.on("/api/ramp",     handleRamp);
  server.on("/api/lock",     handleLock);
  server.on("/api/pan",      handlePan);
  server.on("/api/yawreset", handleYawReset);
  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
  Serial.print("Open http://");
  Serial.println(WiFi.softAPIP());
  Serial.println("ECOnova ready");
}

void loop() {
  server.handleClient();
  readSerialTest();
  updateSensor();
  updateImu();
  updateMotors();
}
