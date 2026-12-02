#pragma once

#include <Arduino.h>

const char WEB_PAGE_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>GY-91 Data Acquisition</title>
<style>
:root{
  --bg:#0b1120;--card:#111827;--card2:#1a2234;--border:#263248;
  --text:#e5e7eb;--muted:#94a3b8;--accent:#38bdf8;--ok:#22c55e;
  --warn:#f59e0b;--err:#ef4444;--rec:#f43f5e;
}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--text);line-height:1.4;padding:16px}
.wrap{max-width:1100px;margin:0 auto}
header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px;margin-bottom:16px;padding-bottom:14px;border-bottom:1px solid var(--border)}
h1{font-size:1.35rem;font-weight:700;letter-spacing:.2px}
.sub{font-size:.82rem;color:var(--muted)}
.pill{display:inline-flex;align-items:center;gap:6px;padding:5px 11px;border-radius:999px;font-size:.78rem;font-weight:600;background:var(--card2);border:1px solid var(--border)}
.dot{width:8px;height:8px;border-radius:50%;background:var(--muted)}
.dot.ok{background:var(--ok)}.dot.rec{background:var(--rec);animation:pulse 1s infinite}.dot.err{background:var(--err)}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.3}}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:12px;margin-bottom:14px}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:14px}
.label{font-size:.75rem;text-transform:uppercase;letter-spacing:.6px;color:var(--muted);margin-bottom:4px}
.val{font-size:1.35rem;font-weight:700;font-variant-numeric:tabular-nums}
.small{font-size:.8rem;color:var(--muted);margin-top:4px}
.prog-wrap{width:100%;height:10px;background:#0f172a;border-radius:999px;overflow:hidden;border:1px solid var(--border);margin-top:10px}
.prog-bar{height:100%;width:0%;background:linear-gradient(90deg,var(--accent),var(--ok));transition:width .18s ease}
.controls{display:flex;flex-wrap:wrap;gap:10px;margin-bottom:14px}
button{cursor:pointer;border:none;border-radius:10px;padding:12px 18px;font-size:.9rem;font-weight:700;color:#fff;transition:transform .08s,opacity .15s}
button:active{transform:scale(.98)}
button:disabled{opacity:.42;cursor:not-allowed}
.btn-start{background:#e11d48}
.btn-dl{background:#0284c7}
.btn-rec{background:#334155;border:1px solid var(--border)}
.banner{display:none;padding:11px 14px;border-radius:10px;font-size:.88rem;margin-bottom:14px;border:1px solid transparent}
.banner.show{display:block}
.banner.ok{background:rgba(34,197,94,.12);border-color:rgba(34,197,94,.38);color:#bbf7d0}
.banner.warn{background:rgba(245,158,11,.12);border-color:rgba(245,158,11,.38);color:#fde68a}
.banner.err{background:rgba(239,68,68,.12);border-color:rgba(239,68,68,.38);color:#fecaca}
.sensors-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:12px;margin-bottom:14px}
.srow{display:flex;justify-content:space-between;padding:5px 0;border-bottom:1px solid rgba(38,50,72,.55);font-size:.9rem;font-variant-numeric:tabular-nums}
.srow:last-child{border-bottom:none}
.charts{display:grid;grid-template-columns:repeat(auto-fit,minmax(320px,1fr));gap:12px;margin-bottom:14px}
canvas{width:100%;height:180px;display:block;background:#0a0f1d;border-radius:8px;border:1px solid var(--border);margin-top:8px}
.legend{display:flex;gap:12px;font-size:.78rem;color:var(--muted);margin-top:6px}
.legend span::before{content:"";display:inline-block;width:10px;height:3px;vertical-align:middle;margin-right:5px}
.lx::before{background:#38bdf8}.ly::before{background:#22c55e}.lz::before{background:#f59e0b}
footer{font-size:.78rem;color:var(--muted);padding:10px 2px;border-top:1px solid var(--border)}
code{background:var(--card2);padding:1px 5px;border-radius:4px;font-size:.76rem}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <h1>GY-91 Data Acquisition</h1>
      <div class="sub">ESP32 HW-724 + GY-91 &bull; RAM + LittleFS &bull; 10 Hz / 20 s</div>
    </div>
    <div style="display:flex;gap:8px;flex-wrap:wrap">
      <div class="pill"><span id="connDot" class="dot"></span><span id="connText">Conectando...</span></div>
      <div class="pill"><span id="acqDot" class="dot"></span><span id="acqText">IDLE</span></div>
    </div>
  </header>

  <div id="banner" class="banner"></div>

  <div class="grid">
    <div class="card">
      <div class="label">Estado da Aquisicao</div>
      <div id="stateVal" class="val">IDLE</div>
      <div id="flashInfo" class="small">Flash: --</div>
    </div>
    <div class="card">
      <div class="label">Tempo de Gravacao</div>
      <div id="timeVal" class="val">0.0 / 20.0 s</div>
      <div class="prog-wrap"><div id="progBar" class="prog-bar"></div></div>
    </div>
    <div class="card">
      <div class="label">Amostras Registradas</div>
      <div id="samplesVal" class="val">0 / 200</div>
      <div id="flushInfo" class="small">Sincronizado Flash: 0</div>
    </div>
    <div class="card">
      <div class="label">Ultima Gravacao Valida</div>
      <div id="lastRecVal" class="val">Nenhuma</div>
      <div id="crcInfo" class="small">CRC32: --</div>
    </div>
  </div>

  <div class="controls">
    <button id="btnStart" class="btn-start" onclick="startRec()">INICIAR GRAVACAO (20s)</button>
    <button id="btnDownload" class="btn-dl" onclick="downloadCsv()" disabled>BAIXAR ULTIMA GRAVACAO</button>
    <button id="btnRecover" class="btn-rec" onclick="recoverData()">RECUPERAR DADOS</button>
  </div>

  <div class="sensors-grid">
    <div class="card">
      <div class="label">Acelerometro (g)</div>
      <div class="srow"><span>Eixo X</span><strong id="ax">--</strong></div>
      <div class="srow"><span>Eixo Y</span><strong id="ay">--</strong></div>
      <div class="srow"><span>Eixo Z</span><strong id="az">--</strong></div>
      <div id="imuChip" class="small">IMU: --</div>
    </div>
    <div class="card">
      <div class="label">Giroscopio (&deg;/s)</div>
      <div class="srow"><span>Gx</span><strong id="gx">--</strong></div>
      <div class="srow"><span>Gy</span><strong id="gy">--</strong></div>
      <div class="srow"><span>Gz</span><strong id="gz">--</strong></div>
      <div id="rpInfo" class="small">Roll / Pitch: --</div>
    </div>
    <div class="card">
      <div class="label">Magnetometro (&micro;T)</div>
      <div class="srow"><span>Mx</span><strong id="mx">--</strong></div>
      <div class="srow"><span>My</span><strong id="my">--</strong></div>
      <div class="srow"><span>Mz</span><strong id="mz">--</strong></div>
      <div id="magInfo" class="small">Status: --</div>
    </div>
    <div class="card">
      <div class="label">Ambiente / BMP280</div>
      <div class="srow"><span>Temperatura</span><strong id="temp">--</strong></div>
      <div class="srow"><span>Pressao</span><strong id="press">--</strong></div>
      <div class="srow"><span>Altitude est.</span><strong id="alt">--</strong></div>
      <div id="bmpInfo" class="small">BMP280: --</div>
    </div>
  </div>

  <div class="charts">
    <div class="card">
      <div class="label">Acelerometro em Tempo Real (g)</div>
      <canvas id="cAccel" width="460" height="180"></canvas>
      <div class="legend"><span class="lx">Ax</span><span class="ly">Ay</span><span class="lz">Az</span></div>
    </div>
    <div class="card">
      <div class="label">Giroscopio em Tempo Real (&deg;/s)</div>
      <canvas id="cGyro" width="460" height="180"></canvas>
      <div class="legend"><span class="lx">Gx</span><span class="ly">Gy</span><span class="lz">Gz</span></div>
    </div>
  </div>

  <footer>
    Formato CSV: <code>timestamp_ms,ax,ay,az,gx,gy,gz,mx,my,mz,temperature,pressure,altitude</code>
    &bull; Unidades: <code>ms</code>, <code>g</code>, <code>&deg;/s</code>, <code>&micro;T</code>, <code>&deg;C</code>, <code>hPa</code>, <code>m</code>.
  </footer>
</div>

<script>
const MAX_PTS=60;
const hist={ax:[],ay:[],az:[],gx:[],gy:[],gz:[]};
let lastAlert="";

function $(id){return document.getElementById(id)}
function fmt(v,d){return (v===null||v===undefined||Number.isNaN(v))?"--":Number(v).toFixed(d)}

function showBanner(type,msg){
  const b=$("banner");
  if(!msg){b.className="banner";b.textContent="";return;}
  b.className="banner show "+type;
  b.textContent=msg;
}

function pushHist(arr,val){
  arr.push(typeof val==="number"?val:0);
  if(arr.length>MAX_PTS)arr.shift();
}

function drawChart(canvasId,seriesList,minFixed,maxFixed){
  const c=$(canvasId),ctx=c.getContext("2d");
  const w=c.width,h=c.height;
  ctx.clearRect(0,0,w,h);
  ctx.strokeStyle="#1e293b";ctx.lineWidth=1;
  for(let i=1;i<4;i++){const y=(h/4)*i;ctx.beginPath();ctx.moveTo(0,y);ctx.lineTo(w,y);ctx.stroke();}

  let minV=minFixed,maxV=maxFixed;
  if(minV===null){
    minV=Infinity;maxV=-Infinity;
    for(const s of seriesList){for(const v of s.data){if(v<minV)minV=v;if(v>maxV)maxV=v;}}
    if(!Number.isFinite(minV)||minV===maxV){minV=-10;maxV=10;}
    const pad=(maxV-minV)*0.15||1;
    minV-=pad;maxV+=pad;
  }

  ctx.fillStyle="#64748b";ctx.font="11px monospace";
  ctx.fillText(maxV.toFixed(1),4,12);
  ctx.fillText(minV.toFixed(1),4,h-4);

  for(const s of seriesList){
    if(s.data.length<2)continue;
    ctx.strokeStyle=s.color;ctx.lineWidth=1.8;ctx.beginPath();
    for(let i=0;i<s.data.length;i++){
      const x=(i/(MAX_PTS-1))*w;
      const norm=(s.data[i]-minV)/(maxV-minV);
      const y=h-Math.max(0,Math.min(1,norm))*h;
      if(i===0)ctx.moveTo(x,y);else ctx.lineTo(x,y);
    }
    ctx.stroke();
  }
}

async function fetchJson(url,opts){
  const ctrl=new AbortController();
  const t=setTimeout(()=>ctrl.abort(),2500);
  try{
    const r=await fetch(url,Object.assign({cache:"no-store",signal:ctrl.signal},opts||{}));
    const data=await r.json();
    return {ok:r.ok,status:r.status,data};
  }finally{clearTimeout(t);}
}

async function startRec(){
  $("btnStart").disabled=true;
  showBanner("warn","Iniciando gravacao de 20 segundos em RAM + Flash...");
  try{
    const res=await fetchJson("/start",{method:"POST"});
    if(!res.ok||!res.data.ok){
      showBanner("err",res.data.error||"Nao foi possivel iniciar a gravacao.");
    }else{
      lastAlert="";
      showBanner("warn","Gravacao #"+res.data.recordingId+" em andamento (20s @ 10 Hz)...");
    }
  }catch(e){
    showBanner("err","Falha de comunicacao ao iniciar gravacao.");
  }
  await pollStatus();
}

function downloadCsv(){
  window.location.href="/download";
}

async function recoverData(){
  try{
    const res=await fetchJson("/recover");
    const d=res.data;
    if(d.hasValidRecording){
      let msg="Gravacao #"+d.recordingId+" validada na Flash ("+d.sampleCount+" amostras, CRC32 "+d.crc32+"). Pronta para download.";
      if(d.incompleteDetected){msg+=" Aviso: arquivo incompleto anterior ("+d.incompleteBytes+" B) foi detectado e descartado.";}
      showBanner("ok",msg);
    }else{
      let msg="Nenhuma gravacao valida encontrada na Flash.";
      if(d.incompleteDetected){msg="Arquivo incompleto ("+d.incompleteBytes+" B) detectado apos desligamento; nenhuma gravacao completa disponivel.";}
      showBanner("warn",msg);
    }
    await pollStatus();
  }catch(e){
    showBanner("err","Erro ao consultar /recover.");
  }
}

async function pollStatus(){
  try{
    const res=await fetchJson("/status");
    const s=res.data;

    $("connDot").className="dot ok";
    $("connText").textContent="Conectado ("+s.apClients+" disp.)";

    $("acqText").textContent=s.state;
    $("stateVal").textContent=s.state;
    const acqDot=$("acqDot");
    acqDot.className="dot "+(s.recording?"rec":(s.state==="ERROR"?"err":(s.completed||s.hasValidRecording?"ok":"")));

    const sec=(s.elapsedMs/1000).toFixed(1);
    const tgt=(s.targetDurationMs/1000).toFixed(1);
    $("timeVal").textContent=sec+" / "+tgt+" s";
    const pct=Math.min(100,Math.round((s.elapsedMs/Math.max(1,s.targetDurationMs))*100));
    $("progBar").style.width=pct+"%";

    $("samplesVal").textContent=s.sampleCount+" / "+s.maxSamples;
    $("flushInfo").textContent="Sincronizado Flash: "+s.flushedCount+" amostras";
    $("flashInfo").textContent="Flash livre: "+Math.round(s.flashFreeBytes/1024)+" KB / "+Math.round(s.flashTotalBytes/1024)+" KB";

    if(s.hasValidRecording){
      $("lastRecVal").textContent="#"+s.lastRecordingId+" ("+s.lastSampleCount+" am.)";
      $("crcInfo").textContent="CRC32: "+s.lastCrc32+" ("+(s.lastDurationMs/1000).toFixed(1)+" s)";
    }else{
      $("lastRecVal").textContent="Nenhuma";
      $("crcInfo").textContent="CRC32: --";
    }

    $("btnStart").disabled=s.recording;
    $("btnDownload").disabled=s.recording||!s.hasValidRecording;
    $("btnRecover").disabled=s.recording;

    if(s.state==="COMPLETED"&&s.hasValidRecording&&lastAlert!=="done-"+s.lastRecordingId){
      lastAlert="done-"+s.lastRecordingId;
      showBanner("ok","Gravacao #"+s.lastRecordingId+" concluida e validada (CRC32 "+s.lastCrc32+"). Pronto para baixar CSV.");
    }else if(s.state==="ERROR"&&s.lastError){
      showBanner("err","Erro na gravacao: "+s.lastError);
    }else if(s.incompleteDetected&&!s.recording&&lastAlert===""){
      lastAlert="inc";
      showBanner("warn","Arquivo incompleto ("+s.incompleteBytes+" B) detectado apos desligamento anterior e isolado com seguranca.");
    }
  }catch(e){
    $("connDot").className="dot err";
    $("connText").textContent="Sem resposta da ESP32";
  }
}

async function pollSensors(){
  try{
    const res=await fetchJson("/sensors");
    const d=res.data;
    $("ax").textContent=fmt(d.ax,3);
    $("ay").textContent=fmt(d.ay,3);
    $("az").textContent=fmt(d.az,3);
    $("imuChip").textContent=d.imuConnected?("IMU: "+d.chip):"IMU: desconectado";

    $("gx").textContent=fmt(d.gx,2);
    $("gy").textContent=fmt(d.gy,2);
    $("gz").textContent=fmt(d.gz,2);
    $("rpInfo").textContent="Roll: "+fmt(d.roll,1)+" / Pitch: "+fmt(d.pitch,1)+" deg";

    $("mx").textContent=fmt(d.mx,1);
    $("my").textContent=fmt(d.my,1);
    $("mz").textContent=fmt(d.mz,1);
    $("magInfo").textContent=d.magValid?"AK8963 ativo":"Indisponivel";

    $("temp").textContent=d.temperature!==null?fmt(d.temperature,2)+" C":"--";
    $("press").textContent=d.pressure!==null?fmt(d.pressure,2)+" hPa":"--";
    $("alt").textContent=d.altitude!==null?fmt(d.altitude,1)+" m":"--";
    $("bmpInfo").textContent=d.bmpReady?"BMP280 ativo":"BMP280 ausente";

    if(d.imuConnected){
      pushHist(hist.ax,d.ax);pushHist(hist.ay,d.ay);pushHist(hist.az,d.az);
      pushHist(hist.gx,d.gx);pushHist(hist.gy,d.gy);pushHist(hist.gz,d.gz);
      drawChart("cAccel",[{data:hist.ax,color:"#38bdf8"},{data:hist.ay,color:"#22c55e"},{data:hist.az,color:"#f59e0b"}],-2.5,2.5);
      drawChart("cGyro",[{data:hist.gx,color:"#38bdf8"},{data:hist.gy,color:"#22c55e"},{data:hist.gz,color:"#f59e0b"}],null,null);
    }
  }catch(e){}
}

async function loopPoll(){
  await pollStatus();
  await pollSensors();
  setTimeout(loopPoll,250);
}
loopPoll();
</script>
</body>
</html>
)rawliteral";
