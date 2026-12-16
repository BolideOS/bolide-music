#ifndef UPLOADPAGE_H
#define UPLOADPAGE_H

// The single page the watch serves to a browser on the same network. It talks
// to the /api endpoints of UploadServer and holds no secrets: the PIN is typed
// in and sent as the X-Pin header. File names are only ever set as text.
inline const char *uploadPageHtml()
{
    return R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Songs on the watch</title>
<style>
body{font:16px system-ui,sans-serif;margin:0;background:#101418;color:#e8eaed}
main{max-width:640px;margin:0 auto;padding:16px}
h1{font-size:22px;margin:0 0 4px}
p{margin:4px 0}
.sub{color:#9aa0a6}
.bar{height:8px;background:#2a2f36;border-radius:4px;overflow:hidden;margin:10px 0 4px}
.bar>div{height:100%;background:#4fc3f7;width:0}
.drop{border:2px dashed #4a5058;border-radius:12px;padding:22px;text-align:center;margin:16px 0}
.drop.over{border-color:#4fc3f7}
button,label.btn{font:inherit;padding:10px 16px;border-radius:8px;border:0;background:#2f6fed;color:#fff;cursor:pointer;display:inline-block}
button.del{background:#6b2b2b;padding:6px 12px}
input[type=password],input[type=text]{font:inherit;padding:10px;border-radius:8px;border:1px solid #4a5058;background:#181d22;color:#e8eaed;width:9em;letter-spacing:.2em}
ul{list-style:none;padding:0;margin:0}
li{display:flex;align-items:center;gap:8px;padding:10px 0;border-bottom:1px solid #2a2f36}
li .n{flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
li .s{color:#9aa0a6;font-size:14px}
#msg{min-height:1.4em;color:#ffb4ab}
#prog{color:#9aa0a6;min-height:1.4em}
[hidden]{display:none!important}
</style></head><body><main>
<h1>Songs on the watch</h1>
<form id="pinform" hidden>
<p class="sub">Enter the PIN shown on the watch.</p>
<p><input id="pin" type="text" inputmode="numeric" autocomplete="off" maxlength="6" autofocus>
<button type="submit">Connect</button></p>
</form>
<section id="app" hidden>
<p class="sub" id="usage"></p>
<div class="bar"><div id="fill"></div></div>
<div class="drop" id="drop">
<p>Drop songs here or</p>
<p><label class="btn">Choose files<input id="files" type="file" multiple hidden
accept=".mp3,.flac,.ogg,.oga,.wav,audio/*"></label></p>
<p class="sub">mp3, flac, ogg, wav</p>
</div>
<p id="prog"></p>
<ul id="list"></ul>
</section>
<p id="msg"></p>
</main>
<script>
"use strict";
var $=function(id){return document.getElementById(id)};
var pin=sessionStorage.getItem("pin")||"";
var quota=0,used=0,busy=false,names={};
var EXT=/\.(mp3|flac|ogg|oga|wav)$/i;

function mb(b){return b>=1073741824?(b/1073741824).toFixed(1)+" GB":Math.round(b/1048576)+" MB"}
function say(t){$("msg").textContent=t||""}
function api(method,url,body,progress){
  return new Promise(function(resolve,reject){
    var x=new XMLHttpRequest();
    x.open(method,url);
    x.setRequestHeader("X-Pin",pin);
    x.responseType="text";
    if(progress)x.upload.onprogress=progress;
    x.onload=function(){
      var j={};try{j=JSON.parse(x.responseText)}catch(e){}
      if(x.status===200)resolve(j);
      else reject({status:x.status,message:j.message||("Error "+x.status)});
    };
    x.onerror=function(){reject({status:0,message:"Lost the connection to the watch."})};
    x.send(body||null);
  });
}
function askPin(){
  $("app").hidden=true;$("pinform").hidden=false;$("pin").value="";$("pin").focus();
}
function fail(e){
  if(e.status===401){sessionStorage.removeItem("pin");pin="";askPin();say(e.message)}
  else say(e.message);
}
function render(d){
  quota=d.quota;used=d.used;names={};
  $("usage").textContent=mb(d.used)+" of "+mb(d.quota)+" used";
  $("fill").style.width=Math.min(100,d.quota?100*d.used/d.quota:0)+"%";
  var ul=$("list");ul.textContent="";
  d.files.forEach(function(f){
    names[f.name]=f.size;
    var li=document.createElement("li"),n=document.createElement("span"),
        s=document.createElement("span"),b=document.createElement("button");
    n.className="n";n.textContent=f.name;
    s.className="s";s.textContent=mb(f.size);
    b.className="del";b.textContent="Delete";
    b.onclick=function(){
      if(!confirm("Delete "+f.name+"?"))return;
      api("POST","/api/delete?name="+encodeURIComponent(f.name))
        .then(refresh,fail);
    };
    li.appendChild(n);li.appendChild(s);li.appendChild(b);ul.appendChild(li);
  });
}
function refresh(){
  return api("GET","/api/list").then(function(d){
    $("pinform").hidden=true;$("app").hidden=false;say("");render(d);
  },fail);
}
function upload(files){
  if(busy)return;
  var q=Array.prototype.slice.call(files),done=0,total=q.length;
  busy=true;say("");
  (function next(){
    var f=q.shift();
    if(!f){busy=false;$("prog").textContent="";refresh();return}
    done++;
    var label="("+done+"/"+total+") "+f.name;
    if(!EXT.test(f.name)){say("Skipped "+f.name+": not an mp3, flac, ogg or wav file.");return next()}
    var replaces=names.hasOwnProperty(f.name)?names[f.name]:0;
    if(used-replaces+f.size>quota){say("Skipped "+f.name+": not enough space left.");return next()}
    $("prog").textContent="Uploading "+label;
    api("PUT","/api/upload?name="+encodeURIComponent(f.name),f,function(e){
      if(e.lengthComputable)
        $("prog").textContent="Uploading "+label+" "+Math.round(100*e.loaded/e.total)+"%";
    }).then(function(){used=used-replaces+f.size;names[f.name]=f.size;next()},
            function(e){busy=false;$("prog").textContent="";fail(e);refresh()});
  })();
}
$("pinform").onsubmit=function(e){
  e.preventDefault();pin=$("pin").value.trim();
  sessionStorage.setItem("pin",pin);refresh();
};
$("files").onchange=function(){upload(this.files);this.value=""};
var drop=$("drop");
["dragenter","dragover"].forEach(function(t){drop.addEventListener(t,function(e){e.preventDefault();drop.classList.add("over")})});
["dragleave","drop"].forEach(function(t){drop.addEventListener(t,function(e){e.preventDefault();drop.classList.remove("over")})});
drop.addEventListener("drop",function(e){upload(e.dataTransfer.files)});
if(pin)refresh();else askPin();
</script></body></html>
)HTML";
}

#endif // UPLOADPAGE_H
