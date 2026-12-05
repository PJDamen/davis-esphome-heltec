#pragma once

// Self-contained dashboard page served at /dash (no external scripts, charts drawn on a canvas).
static const char DASH_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="nl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Weerstation</title>
<style>
:root{--bg:#f5f5f3;--card:#fff;--tx:#1a1a1a;--tx2:#666;--bd:#e3e3e0;--ac:#257de0;--ac2:#e6f0fc;--wr:#fdecd2;--wt:#7a4a05}
@media(prefers-color-scheme:dark){:root{--bg:#141414;--card:#1f1f1f;--tx:#efefef;--tx2:#9c9c9c;--bd:#333;--ac:#338ced;--ac2:#1d2f45;--wr:#4a3510;--wt:#f5c97a}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--tx);font:15px/1.4 system-ui,-apple-system,Segoe UI,sans-serif;padding:14px;max-width:900px;margin:auto}
header{display:flex;justify-content:space-between;align-items:baseline;flex-wrap:wrap;gap:6px;margin-bottom:10px}
h1{font-size:18px;font-weight:600;margin:0}
.sub{font-size:12px;color:var(--tx2)}
.chips{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:10px;min-height:4px}
.chip{font-size:12px;padding:3px 10px;border-radius:8px;background:var(--card);color:var(--tx2);border:1px solid var(--bd)}
.chip.on{background:var(--wr);color:var(--wt);border-color:transparent}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:10px;margin-bottom:14px}
.t{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:10px 12px}
.t .l{font-size:12px;color:var(--tx2)}
.t .v{font-size:22px;font-weight:600;font-variant-numeric:tabular-nums}
.t .u{font-size:13px;font-weight:400;color:var(--tx2);margin-left:3px}
.box{background:var(--card);border:1px solid var(--bd);border-radius:12px;padding:12px}
.bar{display:flex;flex-wrap:wrap;gap:6px;margin-bottom:8px;align-items:center}
.bar .sp{flex:1}
button{font:inherit;font-size:13px;padding:5px 12px;border-radius:8px;border:1px solid var(--bd);background:var(--card);color:var(--tx);cursor:pointer}
button.on{background:var(--ac2);color:var(--ac);border-color:var(--ac)}
canvas{width:100%;height:240px;display:block;touch-action:none}
#tip{font-size:12px;color:var(--tx2);min-height:18px;margin-top:4px}
</style></head><body>
<header><h1 id="ttl">Weerstation</h1><span class="sub" id="upd">laden...</span></header>
<div class="chips" id="warn"></div>
<div class="bar" id="btn"></div>
<div class="grid" id="tiles"></div>
<div class="box">
<div class="bar" id="rng">
<button data-r="d" class="on">Dag</button><button data-r="w">Week</button><button data-r="m">Maand</button><button data-r="y">Jaar</button>
<span class="sp"></span><span class="sub" id="stp"></span></div>
<div class="bar" id="ser"></div>
<canvas id="cv"></canvas>
<div id="tip">&nbsp;</div>
</div>
<script>
var SER=[{n:"Temperatuur",u:"°C",c:"#e5533d",bar:0},{n:"Vochtigheid",u:"%",c:"#257de0",bar:0},{n:"Wind",u:"m/s",c:"#00a888",bar:0},{n:"Windstoot",u:"m/s",c:"#6a4ce2",bar:0},{n:"Regen",u:"mm",c:"#257de0",bar:1},{n:"Druk",u:"hPa",c:"#d28e05",bar:0}];
var STEP={d:"5 min",w:"30 min",m:"2 uur",y:"1 dag"};
var rng="d",ser=0,H=null,pts=[];
var $=function(i){return document.getElementById(i)};
function ce(t,c,x){var e=document.createElement(t);if(c)e.className=c;if(x!==undefined)e.textContent=x;return e}
function loadData(){
 fetch("/api/data").then(function(r){return r.json()}).then(function(d){
  $("ttl").textContent=d.title;document.title=d.title;
  var w=$("warn");w.textContent="";
  d.warn.forEach(function(x){w.appendChild(ce("span","chip"+(x.on?" on":""),x.l))});
  var bb=$("btn");if(!bb.childNodes.length)d.btn.forEach(function(l,i){var b=ce("button","",l);b.onclick=function(){b.disabled=true;
   fetch("/api/press?i="+i,{method:"POST"}).then(function(r){b.textContent=r.ok?l+" ✓":l+" ✗"}).catch(function(){b.textContent=l+" ✗"}).then(function(){setTimeout(function(){b.textContent=l;b.disabled=false},2500)})};bb.appendChild(b)});
  var g=$("tiles");g.textContent="";
  d.tiles.forEach(function(x){var t=ce("div","t");t.appendChild(ce("div","l",x.l));
   var v=ce("div","v",x.v===null?"-":String(x.v));if(x.v!==null&&x.u)v.appendChild(ce("span","u",x.u));t.appendChild(v);g.appendChild(t)});
  d.txt.forEach(function(x){var t=ce("div","t");t.appendChild(ce("div","l",x.l));t.appendChild(ce("div","v",x.v));g.appendChild(t)});
  $("upd").textContent="Bijgewerkt "+new Date().toLocaleTimeString("nl-NL");
 }).catch(function(){$("upd").textContent="geen verbinding"});
}
function loadHist(){
 fetch("/api/hist?r="+rng).then(function(r){return r.json()}).then(function(h){H=h;draw()}).catch(function(){});
}
function fmtT(le){var d=new Date(le*1000),p=function(n){return n<10?"0"+n:""+n};
 var dm=p(d.getUTCDate())+"-"+p(d.getUTCMonth()+1);
 if(rng=="y")return dm;if(rng=="d")return p(d.getUTCHours())+":"+p(d.getUTCMinutes());
 return dm+" "+p(d.getUTCHours())+":00"}
function draw(){
 var cv=$("cv"),dpr=window.devicePixelRatio||1,W=cv.clientWidth,Ht=cv.clientHeight;
 cv.width=W*dpr;cv.height=Ht*dpr;var c=cv.getContext("2d");c.scale(dpr,dpr);c.clearRect(0,0,W,Ht);
 $("stp").textContent="Stap: "+STEP[rng];pts=[];
 if(!H)return;
 var s=SER[ser],v=H.s[ser],n=H.n,step=H.step;
 var mn=1e9,mx=-1e9;
 v.forEach(function(x){if(x!==null){if(x<mn)mn=x;if(x>mx)mx=x}});
 var cs=getComputedStyle(document.body),tx=cs.getPropertyValue("--tx2").trim()||"#888",gd=cs.getPropertyValue("--bd").trim()||"#ddd";
 if(mn>mx){c.fillStyle=tx;c.font="13px system-ui";c.fillText("Nog geen gegevens",10,24);return}
 if(s.bar){mn=0;if(mx<=0)mx=1}else{var pad=(mx-mn)*0.1||1;mn-=pad;mx+=pad}
 var L=44,R=8,T=8,B=22,pw=W-L-R,ph=Ht-T-B;
 c.font="11px system-ui";c.fillStyle=tx;c.strokeStyle=gd;c.lineWidth=1;
 for(var i=0;i<=4;i++){var y=T+ph*i/4,val=mx-(mx-mn)*i/4;c.beginPath();c.moveTo(L,y);c.lineTo(W-R,y);c.stroke();
  c.textAlign="right";c.fillText(val.toFixed(Math.abs(mx-mn)<10?1:0),L-4,y+4)}
 c.textAlign="center";
 for(var k=0;k<=4;k++){var idx=Math.round((n-1)*k/4),tt=H.end-(n-1-idx)*step;c.fillText(fmtT(tt),L+pw*idx/(n-1||1),Ht-6)}
 c.strokeStyle=s.c;c.fillStyle=s.c;c.lineWidth=2;
 var bw=Math.max(1,pw/n-1);
 if(s.bar){v.forEach(function(x,i){if(x===null)return;var px=L+pw*i/n,hh=ph*(x-mn)/(mx-mn);c.fillRect(px,T+ph-hh,bw,hh);pts.push({x:px+bw/2,i:i})})}
 else{c.beginPath();var pen=false;v.forEach(function(x,i){if(x===null){pen=false;return}
   var px=L+pw*i/(n-1||1),py=T+ph*(1-(x-mn)/(mx-mn));if(!pen){c.moveTo(px,py);pen=true}else c.lineTo(px,py);pts.push({x:px,i:i})});c.stroke()}
 cv._geo={L:L,R:R,W:W}
}
function tip(ev){
 if(!H||!pts.length)return;var cv=$("cv"),r=cv.getBoundingClientRect(),x=(ev.touches?ev.touches[0].clientX:ev.clientX)-r.left;
 var best=pts[0],bd=1e9;pts.forEach(function(p){var d=Math.abs(p.x-x);if(d<bd){bd=d;best=p}});
 var s=SER[ser],val=H.s[ser][best.i],tt=H.end-(H.n-1-best.i)*H.step;
 $("tip").textContent=fmtT(tt)+"  "+s.n+": "+val.toFixed(1)+" "+s.u;
}
document.querySelectorAll("#rng button").forEach(function(b){b.onclick=function(){
 document.querySelectorAll("#rng button").forEach(function(x){x.classList.remove("on")});b.classList.add("on");rng=b.getAttribute("data-r");H=null;draw();loadHist()}});
SER.forEach(function(s,i){var b=ce("button",i==0?"on":"",s.n);b.onclick=function(){ser=i;
 Array.prototype.forEach.call($("ser").children,function(x){x.classList.remove("on")});b.classList.add("on");draw()};$("ser").appendChild(b)});
var cvEl=$("cv");cvEl.addEventListener("mousemove",tip);cvEl.addEventListener("touchmove",tip);cvEl.addEventListener("touchstart",tip);
window.addEventListener("resize",draw);
loadData();loadHist();setInterval(loadData,5000);setInterval(loadHist,60000);
</script></body></html>)HTML";
