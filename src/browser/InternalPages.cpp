#include "InternalPages.h"

#include "../util/Html.h"
#include "../util/WinUtil.h"

#include <algorithm>
#include <cctype>

namespace aegis::pages {
namespace {

const char* kCss = R"(
body{background:radial-gradient(ellipse at 15% 0%,#193b45,transparent 45%),linear-gradient(150deg,#0c1721,#121e29);min-height:100vh;color:#e8f3f3;font-family:'Segoe UI',sans-serif;margin:0}
.wrap{max-width:780px;margin:0 auto;padding:64px 28px}
h1{font-size:32px;letter-spacing:-.03em;font-weight:650;margin:0 0 8px}
h1 span{color:#4cc2ff}
.sub{color:#9a9ca5;font-size:13px;margin-bottom:28px}
input[type=text],select{background:rgba(36,54,64,.8);border:1px solid #3b535d;color:#e8f3f3;border-radius:10px;padding:10px 12px;font-size:13px;width:100%;box-sizing:border-box}
label{display:block;font-size:12px;color:#9a9ca5;margin:16px 0 6px}
.row{display:flex;align-items:center;gap:10px;margin:10px 0;font-size:13px}
.row input[type=checkbox]{width:16px;height:16px}
button{background:rgba(40,60,69,.8);border:1px solid #405860;color:#e8f3f3;border-radius:10px;padding:8px 16px;font-size:13px;cursor:pointer}
button:hover{background:#385760;border-color:#72d8d1}
button.danger{border-color:#f85149;color:#f85149}
.btnrow{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
.note{font-size:12px;color:#9a9ca5;margin-top:24px;line-height:1.6}
.search{display:flex;gap:8px;margin:8px 0 24px}
.search input{flex:1;min-width:0;padding:14px 16px;font-size:15px;border-radius:10px;background:#202b36;border:1px solid #364756;color:#f0f5f8;outline:none}.search input:focus{border-color:#4cc2ff}
.search button{border-radius:8px;padding:0 20px}
.links{display:grid;grid-template-columns:repeat(4,1fr);gap:10px}
.link{background:#1b2731;border:1px solid #30404d;border-radius:12px;padding:16px;cursor:pointer;overflow:hidden}
.link:hover{border-color:#4cc2ff}
.link .t{font-size:13px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.link .u{font-size:11px;color:#9a9ca5;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;margin-top:3px}
.status{margin-top:28px;font-size:12px;color:#9a9ca5;line-height:1.8}
.status b{color:#e8e9ec}
.errbox{background:#23242a;border:1px solid #33343c;border-radius:10px;padding:28px;margin-top:24px}
.errbox h2{margin:0 0 8px;font-size:20px}
.errbox .url{color:#9a9ca5;font-size:12px;word-break:break-all;margin:8px 0 16px}
table{border-collapse:collapse;width:100%;font-size:13px}
td{padding:6px 10px;border-bottom:1px solid #2a2b32}
td:first-child{color:#4cc2ff;white-space:nowrap;width:180px}
)";

std::string jsBool(bool b) { return b ? "true" : "false"; }

} // namespace

std::string newTabPage(const Settings& settings, const BookmarkStore& bookmarks,
                       bool isPrivate) {
    std::string links = "[";
    int shown = 0;
    for (const auto& b : bookmarks.entries()) {
        if (shown >= 12) break;
        if (shown++) links += ",";
        links += "{\"t\":" + html::jsString(b.name.empty() ? b.url : b.name) +
                 ",\"u\":" + html::jsString(b.url) + "}";
    }
    links += "]";
    auto validColor = [](const std::string& value) {
        if (value.size() != 7 || value[0] != '#') return false;
        for (size_t i = 1; i < value.size(); ++i)
            if (!std::isxdigit(static_cast<unsigned char>(value[i]))) return false;
        return true;
    };
    auto validImage = [](const std::string& value) {
        size_t comma = value.find(',');
        if (comma == std::string::npos || value.size() > 550000 || comma + 1 == value.size()) return false;
        std::string prefix = value.substr(0, comma + 1);
        if (prefix != "data:image/png;base64," && prefix != "data:image/jpeg;base64," &&
            prefix != "data:image/webp;base64,") return false;
        for (size_t i = comma + 1; i < value.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(value[i]);
            if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=')) return false;
        }
        return true;
    };
    std::string backgroundCss;
    if (settings.homeBackground == "solid" && validColor(settings.homeColor))
        backgroundCss = "body{background:" + settings.homeColor + "}body:before{display:none}";
    else if (settings.homeBackground == "offensive")
        backgroundCss = "body{background:radial-gradient(ellipse at 12% 0%,#4b2836,transparent 48%),linear-gradient(145deg,#17141f,#261c29 60%,#141a23)}";
    else if (settings.homeBackground == "defensive")
        backgroundCss = "body{background:radial-gradient(ellipse at 15% 0%,#17473f,transparent 48%),linear-gradient(145deg,#0c1c20,#15302d 60%,#101d28)}";
    else if (settings.homeBackground == "slate")
        backgroundCss = "body{background:linear-gradient(135deg,#182635,#292f40 55%,#162429)}";
    else if (settings.homeBackground == "image" && validImage(settings.homeImage))
        backgroundCss = "body{background:linear-gradient(rgba(7,19,27," +
                        std::to_string(std::clamp(settings.homeImageShade, 0, 90) / 100.0) +
                        "),rgba(7,19,27," +
                        std::to_string(std::clamp(settings.homeImageShade, 0, 90) / 100.0) +
                        ")),url('" + settings.homeImage + "') center/cover fixed}";
    const SearchEngine* engine = findSearchEngine(settings.searchEngineId);
    const std::string engineName = html::escape(engine ? engine->name : "Google");
    std::string h = R"AEGIS(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><title>New Tab</title><style>
:root{color-scheme:dark;font-family:Segoe UI,system-ui,sans-serif;color:#e9f5f5}
*{box-sizing:border-box}body{margin:0;min-height:100vh;background:#09131b;
 background-image:radial-gradient(ellipse at 15% 0%,rgba(24,109,120,.32),transparent 42%),
 radial-gradient(ellipse at 86% 18%,rgba(39,65,103,.36),transparent 40%),
 linear-gradient(155deg,#09131b 10%,#101c28 60%,#101922)}
body:before{content:"";position:fixed;inset:0;pointer-events:none;opacity:.16;
 background-image:linear-gradient(rgba(145,211,213,.06) 1px,transparent 1px),linear-gradient(90deg,rgba(145,211,213,.06) 1px,transparent 1px);background-size:54px 54px;mask-image:linear-gradient(to bottom,black,transparent 80%)}
.shell{position:relative;max-width:1160px;margin:auto;padding:34px 44px 50px}
.top{display:flex;align-items:center;justify-content:space-between;gap:16px}
.brand{display:flex;align-items:center;gap:12px}.mark{display:grid;place-items:center;width:42px;height:42px;border:1px solid rgba(114,231,222,.35);background:rgba(76,190,187,.09);border-radius:13px;color:#80e2da}
.word{font-weight:700;letter-spacing:.18em;font-size:13px}.edition{color:#8da6ad;font-size:11px;letter-spacing:.08em;margin-top:3px}
.topright{cursor:pointer;font-family:inherit;font-size:12px;color:#a2bbc0;border:1px solid rgba(157,208,211,.17);padding:9px 13px;border-radius:999px;background:rgba(255,255,255,.035)}
.hero{animation:arrive .45s ease both;max-width:790px;margin:11vh auto 0;text-align:center}.eyebrow{font-size:11px;text-transform:uppercase;letter-spacing:.22em;color:#7cd6d0;font-weight:700}
h1{font-size:clamp(38px,5vw,62px);letter-spacing:-.045em;line-height:1.08;margin:17px 0 12px;font-weight:650}.subtitle{font-size:15px;color:#a1b5be;margin:0 0 32px;line-height:1.6}
.search{display:flex;align-items:center;gap:12px;text-align:left;padding:8px 8px 8px 19px;background:rgba(36,55,66,.68);border:1px solid rgba(173,225,225,.25);border-radius:18px;box-shadow:0 20px 65px rgba(0,0,0,.24),inset 0 1px rgba(255,255,255,.07);backdrop-filter:blur(22px)}
.search:focus-within{border-color:#74dcd6;box-shadow:0 0 0 3px rgba(99,218,210,.12),0 20px 65px rgba(0,0,0,.24)}.search svg{flex:none;color:#9bbdc0}.search input{width:100%;min-width:0;border:0;outline:0;background:transparent;color:#f2fafb;font:15px Segoe UI, sans-serif;padding:12px 0}.search input::placeholder{color:#94aab0}
button{font:inherit;cursor:pointer}.go{border:0;border-radius:11px;background:#79ddd5;color:#10262a;padding:12px 22px;font-size:13px;font-weight:700}.go:hover{background:#9cece5}.go:focus-visible,.quick:focus-visible,.shortcut:focus-visible{outline:2px solid #a3fff5;outline-offset:3px}
.hint{margin:14px 0 0;font-size:12px;color:#8fa6ad}.hint strong{color:#c2d6d8;font-weight:600}
@keyframes arrive{from{opacity:0;transform:translateY(10px)}to{opacity:1;transform:translateY(0)}}
.lower{animation:arrive .55s ease both;margin:9vh auto 0;max-width:900px}.heading{display:flex;align-items:end;justify-content:space-between;gap:12px;margin-bottom:17px}.heading h2{font-size:15px;margin:0;font-weight:650}.heading p{font-size:12px;color:#8fa6ad;margin:5px 0 0}
.shortcuts{display:grid;grid-template-columns:repeat(auto-fill,minmax(145px,1fr));gap:10px}.shortcut{display:flex;align-items:center;gap:12px;text-align:left;padding:14px;border:1px solid rgba(165,207,211,.14);border-radius:15px;background:rgba(39,56,66,.43);color:#e7f2f2;backdrop-filter:blur(16px);min-width:0;transition:background .15s,border-color .15s,transform .15s}.shortcut:hover{background:rgba(54,80,90,.55);border-color:rgba(130,222,215,.42);transform:translateY(-2px)}
.avatar{width:36px;height:36px;flex:none;border-radius:50%;display:grid;place-items:center;background:rgba(111,221,211,.13);color:#9be6df;font-weight:700;font-size:15px}.name{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:13px;font-weight:600}.domain{display:block;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font-size:11px;color:#8fa6ad;margin-top:4px}.empty{grid-column:1/-1;padding:19px;border:1px dashed rgba(165,207,211,.2);border-radius:15px;color:#9db2b7;font-size:13px}
.footer{display:flex;justify-content:space-between;align-items:center;gap:16px;flex-wrap:wrap;border-top:1px solid rgba(173,225,225,.12);margin-top:38px;padding-top:18px}.tools{display:flex;gap:8px;flex-wrap:wrap}.quick{background:rgba(34,51,61,.5);border:1px solid rgba(165,207,211,.16);border-radius:10px;color:#c0d7d9;padding:9px 12px;font-size:12px}.quick:hover{border-color:rgba(130,222,215,.45);color:white}.state{color:#89a4aa;font-size:11px;line-height:1.6}.state b{color:#c2d6d8;font-weight:600}
@media(max-width:600px){.shell{padding:24px 20px}.hero{margin-top:9vh}.topright{display:none}.lower{margin-top:8vh}.go{padding:12px}.heading{align-items:start}.search{gap:8px}}
.group{position:relative;min-width:0}.group .shortcut{width:100%;height:100%;padding-right:39px}.edit{position:absolute;right:8px;top:50%;transform:translateY(-50%);border:0;background:transparent;color:#a7c6c7;border-radius:7px;font-size:16px;padding:5px}.edit:hover{background:#36515a;color:white}.editor{max-width:420px;width:calc(100% - 40px);border:1px solid #54737a;border-radius:18px;background:#1a303a;color:#eaf8f8;padding:24px;box-shadow:0 25px 80px #0009}.editor::backdrop{background:#050d12b8;backdrop-filter:blur(5px)}.editor h2{margin:0 0 14px;font-size:20px}.editor label{display:block;margin:14px 0 6px;color:#b5cbcd;font-size:12px}.editor input,.editor select{width:100%;box-sizing:border-box;border:1px solid #49616b;background:#101f28;border-radius:9px;padding:11px;color:white;font:14px Segoe UI}.editor .actions{display:flex;gap:8px;margin-top:20px}.editor .warn{color:#f0aaa5;margin-left:auto}.editor small{color:#9fb7b9}.add{padding:8px 11px;background:#253e46;border:1px solid #47696e;color:#ccebe8;border-radius:9px;font-size:12px}.add:hover{border-color:#7dd9d1}
@media(prefers-reduced-motion:reduce){*{transition:none!important;animation:none!important}}
 )AEGIS";
    h += backgroundCss;
    h += R"AEGIS(</style></head><body><main class="shell"><header class="top"><div class="brand"><div class="mark" aria-hidden="true"><svg width="23" height="23" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5"><path d="M12 2.5 20 6v5.3c0 4.9-3.1 8-8 10.2-4.9-2.2-8-5.3-8-10.2V6l8-3.5Z"/><path d="m8.4 12 2.3 2.3 5-5"/></svg></div><div><div class="word">AEGIS</div><div class="edition">BROWSER</div></div></div><button class="topright" type="button" id="googleAccount" title="Opens Google sign-in in a website; browser sync is not provided">Google account &nbsp;&rarr;</button></header>
<section class="hero"><div class="eyebrow">Your space to explore</div><h1>Go further, with clarity.</h1><p class="subtitle">A thoughtful starting point for wherever the web takes you.</p>
<form class="search" id="f"><svg aria-hidden="true" width="21" height="21" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7"><circle cx="10.5" cy="10.5" r="6.5"/><path d="m16 16 4 4"/></svg><input id="q" type="text" aria-label="Search or enter a web address" placeholder="Search or enter a web address" autocomplete="off" autofocus><button class="go" type="submit">Search</button></form><p class="hint">Searching with <strong>)AEGIS";
    h += engineName;
    h += R"AEGIS(</strong> &nbsp;&middot;&nbsp; Enter a URL to go directly</p></section>
<section class="lower"><div class="heading"><div><h2>Saved shortcuts</h2><p>Your bookmarks, close at hand.</p></div><button class="add" id="add" type="button">+ Add shortcut</button></div><div class="shortcuts" id="links"></div>
<div class="footer"><div class="tools"><button class="quick" type="button" data-action="tools">Local utilities</button><button class="quick" type="button" data-action="security">Security dashboard</button><button class="quick" type="button" data-action="network">Network tools</button><button class="quick" type="button" data-action="downloads">Downloads</button><button class="quick" type="button" data-action="settings">Settings</button><button class="quick" type="button" id="appearance">Customize background</button></div><div class="state">HTTPS-first <b>)AEGIS";
    h += settings.httpsFirst ? "On" : "Off";
    h += R"AEGIS(</b> &nbsp;&middot;&nbsp; Tracker blocking <b>)AEGIS";
    h += settings.trackingProtection ? "On" : "Off";
    h += R"AEGIS(</b></div></div></section></main><dialog class="editor" id="editor"><form id="editorForm"><h2 id="editorTitle">Add shortcut</h2><small>Shortcuts are saved as bookmarks.</small><label for="shortName">Name</label><input id="shortName" maxlength="200" required><label for="shortUrl">Website URL</label><input id="shortUrl" type="url" placeholder="https://example.com" maxlength="2048" required><div class="actions"><button class="add" type="submit">Save</button><button class="add" id="cancelEdit" type="button">Cancel</button><button class="add warn" id="removeEdit" type="button">Remove</button></div></form></dialog><dialog class="editor" id="appearanceDialog"><form id="appearanceForm"><h2>Home background</h2><small>Home appearance only; themes do not change security settings. Images are stored in the local profile.</small><label for="backgroundMode">Style</label><select id="backgroundMode"><option value="aurora">Aurora gradient</option><option value="slate">Slate gradient</option><option value="offensive">Offensive / ember</option><option value="defensive">Defensive / teal</option><option value="solid">Solid color</option><option value="image">Your image</option></select><label for="backgroundColor">Solid color</label><input id="backgroundColor" type="color"><label for="backgroundImage">Image: choose a browser-supported image (resized for storage)</label><input id="backgroundImage" type="file" accept="image/*"><label for="imageShade">Image dimming (0–90%)</label><input id="imageShade" type="range" min="0" max="90" step="5"><div class="actions"><button class="add" type="submit">Apply</button><button class="add" id="cancelAppearance" type="button">Cancel</button></div></form></dialog><script>
const LINKS=)AEGIS";
    h += links;
    h += ";const PRIVATE=";
    h += isPrivate ? "true" : "false";
    h += ";const APPEARANCE=" + html::jsString(settings.homeBackground) +
         ";const HOME_COLOR=" + html::jsString(validColor(settings.homeColor) ? settings.homeColor : "#101c28") +
         ";const HAS_IMAGE=" + (validImage(settings.homeImage) ? "true" : "false") +
         ";const IMAGE_SHADE=" + std::to_string(std::clamp(settings.homeImageShade, 0, 90));
    h += R"AEGIS(;const send=(action,extra={})=>chrome.webview.postMessage(JSON.stringify({action,...extra}));
const box=document.getElementById('links');const editor=document.getElementById('editor');const n=document.getElementById('shortName'),u=document.getElementById('shortUrl');let old='';function openEditor(b){if(PRIVATE)return;old=b?b.u:'';n.value=b?b.t:'';u.value=b?b.u:'';document.getElementById('editorTitle').textContent=b?'Edit shortcut':'Add shortcut';document.getElementById('removeEdit').hidden=!b;editor.showModal();n.focus()}
function tile(b,editable){const group=document.createElement('div');group.className='group';const button=document.createElement('button');button.type='button';button.className='shortcut';const icon=document.createElement('span');icon.className='avatar';icon.textContent=(b.t.trim().charAt(0)||'?').toUpperCase();const text=document.createElement('span');text.style.minWidth='0';const name=document.createElement('span');name.className='name';name.textContent=b.t;const url=document.createElement('span');url.className='domain';try{url.textContent=new URL(b.u).hostname||b.u}catch(_){url.textContent=b.u}text.append(name,url);button.append(icon,text);button.title=b.t;button.addEventListener('click',()=>send('open',{url:b.u}));group.appendChild(button);if(editable&&!PRIVATE){const edit=document.createElement('button');edit.className='edit';edit.type='button';edit.textContent='...';edit.setAttribute('aria-label','Edit '+b.t);edit.onclick=()=>openEditor(b);group.appendChild(edit)}return group}
if(!LINKS.length){const e=document.createElement('div');e.className='empty';e.textContent='Add a shortcut or use the star in the address bar to save a page.';box.appendChild(e)}for(const b of LINKS)box.appendChild(tile(b,true));document.getElementById('add').hidden=PRIVATE;document.getElementById('add').onclick=()=>openEditor(null);document.getElementById('cancelEdit').onclick=()=>editor.close();document.getElementById('editorForm').onsubmit=e=>{e.preventDefault();let value=u.value.trim();try{const parsed=new URL(value);if(!['http:','https:'].includes(parsed.protocol))throw 0}catch(_){u.setCustomValidity('Enter a valid http or https URL.');u.reportValidity();return}u.setCustomValidity('');send('shortcutSave',{name:n.value.trim(),url:value,old});editor.close()};u.oninput=()=>u.setCustomValidity('');document.getElementById('removeEdit').onclick=()=>{if(old&&confirm('Remove this bookmark?')){send('shortcutDelete',{url:old});editor.close()}};document.getElementById('googleAccount').onclick=()=>send('open',{url:'https://accounts.google.com/'});const appearance=document.getElementById('appearanceDialog'),mode=document.getElementById('backgroundMode'),color=document.getElementById('backgroundColor'),image=document.getElementById('backgroundImage');document.getElementById('appearance').onclick=()=>{mode.value=APPEARANCE;color.value=HOME_COLOR;document.getElementById('imageShade').value=IMAGE_SHADE;appearance.showModal()};document.getElementById('cancelAppearance').onclick=()=>appearance.close();document.getElementById('appearanceForm').onsubmit=e=>{e.preventDefault();const file=image.files[0];if(mode.value==='image'&&file){const objectUrl=URL.createObjectURL(file);const img=new Image();img.onload=()=>{try{if(!img.naturalWidth||!img.naturalHeight)throw new Error('Empty image');let scale=Math.min(1,1600/Math.max(img.naturalWidth,img.naturalHeight));const canvas=document.createElement('canvas'),ctx=canvas.getContext('2d');if(!ctx)throw new Error('Canvas unavailable');let data='';for(let attempt=0;attempt<8;attempt++){canvas.width=Math.max(1,Math.round(img.naturalWidth*scale));canvas.height=Math.max(1,Math.round(img.naturalHeight*scale));ctx.drawImage(img,0,0,canvas.width,canvas.height);data=canvas.toDataURL('image/jpeg',Math.max(.4,.82-attempt*.07));if(data.length<=550000)break;scale*=.8}if(data.length>550000)throw new Error('Image could not be reduced enough');send('homeAppearance',{mode:mode.value,color:color.value,shade:Number(document.getElementById('imageShade').value),image:data});appearance.close()}catch(err){alert('Could not prepare this image: '+err.message)}finally{URL.revokeObjectURL(objectUrl)}};img.onerror=()=>{URL.revokeObjectURL(objectUrl);alert('This image format could not be decoded. Try PNG, JPEG, WebP, GIF, BMP or another format supported by your WebView2 runtime.')};img.src=objectUrl}else{if(mode.value==='image'&&!HAS_IMAGE){alert('Choose an image first.');return}send('homeAppearance',{mode:mode.value,color:color.value,shade:Number(document.getElementById('imageShade').value)});appearance.close()}};
document.getElementById('f').addEventListener('submit',e=>{e.preventDefault();const q=document.getElementById('q').value.trim();if(q)send('search',{q})});document.querySelectorAll('[data-action]').forEach(b=>b.addEventListener('click',()=>send(b.dataset.action)));
</script></body></html>)AEGIS";
    return h;
}

std::string securityDashboard(const Settings& settings) {
    std::string h = R"AEGIS(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Security Dashboard</title><style>
:root{font-family:Segoe UI,system-ui,sans-serif;color:#eef1ff;color-scheme:dark}*{box-sizing:border-box}body{margin:0;min-height:100vh;background:radial-gradient(ellipse at 18% -8%,#3d365d 0,transparent 42%),radial-gradient(ellipse at 100% 22%,#233b63 0,transparent 40%),linear-gradient(150deg,#111423,#181a2d 58%,#111a29)}main{max-width:1120px;margin:auto;padding:46px 34px}.eyebrow{color:#bbb3ff;text-transform:uppercase;font-size:11px;letter-spacing:.2em;font-weight:700}h1{margin:12px 0 10px;font-size:clamp(32px,4vw,48px);letter-spacing:-.04em}p{font-size:14px;line-height:1.6;color:#aab3cd;margin:0}.hero{display:flex;justify-content:space-between;align-items:end;gap:20px}.badge{font-size:12px;color:#c5c0f4;border:1px solid #736baf80;padding:9px 13px;border-radius:999px;background:#38355780}.section{margin-top:36px}.heading{font-size:12px;letter-spacing:.13em;text-transform:uppercase;color:#aeb7d3;margin-bottom:14px;font-weight:700}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:14px}.card{border:1px solid #8093bd30;background:linear-gradient(145deg,#32374e9c,#20293a9c);border-radius:18px;padding:20px;box-shadow:0 14px 40px #0003;backdrop-filter:blur(18px);min-width:0}.card .icon{width:39px;height:39px;border-radius:12px;display:grid;place-items:center;font-weight:800;font-size:16px;background:#6359aa55;color:#e0d8ff}.card:nth-child(2n) .icon{background:#466cc655;color:#bfd7ff}.card:nth-child(3n) .icon{background:#be795555;color:#ffe1bf}.card h2{font-size:15px;margin:15px 0 7px}.card p{font-size:12px;min-height:38px}.state{display:inline-flex;margin-top:13px;border-radius:30px;padding:5px 9px;background:#505d8370;color:#dbe4ff;font-size:11px}.action{display:block;width:100%;margin-top:16px;background:#7068b9;color:white;border:1px solid #9d97e080;border-radius:10px;padding:10px;text-align:center;font:600 12px Segoe UI;cursor:pointer}.action:hover{background:#8279d0}.note{margin-top:30px;color:#9ca9c3;font-size:12px;line-height:1.7}.hero,.section{animation:arrive .4s ease both}@keyframes arrive{from{opacity:0;transform:translateY(8px)}to{opacity:1;transform:translateY(0)}}button:focus-visible{outline:2px solid #d3c7ff;outline-offset:3px}@media(max-width:600px){main{padding:28px 20px}.badge{display:none}}@media(prefers-reduced-motion:reduce){*{animation:none!important;transition:none!important}}
</style></head><body><main><div class="hero"><div><div class="eyebrow">AEGIS / SECURITY WORKSPACE</div><h1>Security dashboard</h1><p>Review configured protections and open the tools you need.</p></div><div class="badge">Your controls, in one place</div></div><section class="section"><div class="heading">Browser configuration</div><div class="grid"><article class="card"><div class="icon">H</div><h2>HTTPS-first</h2><p>Attempt encrypted navigation for eligible HTTP addresses.</p><span class="state">Configured: )AEGIS";
    h += settings.httpsFirst ? "On" : "Off";
    h += R"AEGIS(</span></article><article class="card"><div class="icon">T</div><h2>Tracker blocking</h2><p>Use the built-in, limited tracker-domain list.</p><span class="state">Configured: )AEGIS";
    h += settings.trackingProtection ? "On" : "Off";
    h += R"AEGIS(</span></article><article class="card"><div class="icon">C</div><h2>Third-party cookies</h2><p>Current cookie preference. Changes require a restart.</p><span class="state">Configured: )AEGIS";
    h += settings.blockThirdPartyCookies ? "Blocked" : "Allowed";
    h += R"AEGIS(</span></article><article class="card"><div class="icon">D</div><h2>DNS over HTTPS</h2><p>Secure DNS preference applied at browser startup.</p><span class="state">Configured: )AEGIS";
    h += settings.dnsOverHttps ? "On" : "Off";
    h += R"AEGIS(</span></article></div></section><section class="section"><div class="heading">Explore</div><div class="grid"><article class="card"><div class="icon">&lt;/&gt;</div><h2>Tools workspace</h2><p>Browse local utilities and network diagnostic tools.</p><button class="action" data-action="tools">Open workspace</button></article><article class="card"><div class="icon">N</div><h2>Network diagnostics</h2><p>Choose and run tests only against targets you are authorized to examine.</p><button class="action" data-action="network">Open network tools</button></article><article class="card"><div class="icon">S</div><h2>Browser settings</h2><p>Adjust privacy and other browser preferences.</p><button class="action" data-action="settings">Open settings</button></article><article class="card"><div class="icon">i</div><h2>Site information</h2><p>On a website, select the icon at the left of its address for the site panel.</p></article></div></section><p class="note">Indicators show configured settings, not an independent audit or a security guarantee. Certificate inspection in the site panel uses a separate diagnostic connection.</p></main><script>document.querySelectorAll('[data-action]').forEach(b=>b.addEventListener('click',()=>chrome.webview.postMessage(JSON.stringify({action:b.dataset.action}))));</script></body></html>)AEGIS";
    return h;
}

std::string toolsPage() {
    return R"AEGIS(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Local Utilities</title><style>
:root{color-scheme:dark;font-family:Segoe UI,system-ui,sans-serif;color:#eaf5f5}*{box-sizing:border-box}body{margin:0;min-height:100vh;background:radial-gradient(ellipse at 12% 0%,#193d46,transparent 44%),linear-gradient(145deg,#0a151e,#14212b)}main{max-width:1050px;margin:auto;padding:48px 32px}.tag{font-size:11px;letter-spacing:.2em;font-weight:700;color:#8be0d8}h1{font-size:38px;letter-spacing:-.04em;margin:11px 0}h2{font-size:17px;margin:0 0 8px}p{color:#a8bdc1;line-height:1.6;font-size:13px;margin:0 0 16px}.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px;margin-top:28px}.card{border:1px solid rgba(163,220,217,.17);border-radius:18px;background:rgba(31,49,58,.62);backdrop-filter:blur(18px);padding:22px;box-shadow:0 15px 50px #0002}.wide{grid-column:1/-1}.row{display:flex;gap:10px;align-items:center;flex-wrap:wrap;margin:13px 0}.checks{display:flex;flex-wrap:wrap;gap:14px;font-size:13px;color:#c5d9da}.checks label{display:flex;align-items:center;gap:5px}input[type=number]{width:78px}input[type=number],textarea,input[type=text]{font:14px Segoe UI,sans-serif;color:#ebf8f8;background:#111f28;border:1px solid #45606a;border-radius:10px;padding:11px;outline:none}input:focus,textarea:focus{border-color:#79ddd5}textarea{width:100%;min-height:135px;resize:vertical;font-family:Consolas,monospace}input[type=text]{width:100%;font-family:Consolas,monospace}button{font:600 12px Segoe UI,sans-serif;cursor:pointer;border:1px solid #476970;color:#d2eae8;background:#29414a;border-radius:9px;padding:10px 14px}button:hover{border-color:#85ded5;background:#34565c}.primary{background:#85ddd5;color:#0e272a;border-color:#85ddd5}.primary:hover{background:#a7eee8}button:focus-visible{outline:2px solid #adfff6;outline-offset:2px}.note{font-size:11px;color:#9ab0b5;line-height:1.6}.feedback{min-height:20px;margin-top:8px;color:#a9dcd6;font-size:12px}.error{color:#ffaaa6}.output{margin-top:12px}.nav{display:flex;gap:8px;flex-wrap:wrap;margin-top:18px}@media(max-width:690px){main{padding:30px 20px}.grid{grid-template-columns:1fr}.wide{grid-column:auto}}@media(prefers-reduced-motion:reduce){*{transition:none!important}}
.toolgrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:10px;margin-top:16px}.toolcard{display:block;text-align:left;min-height:90px;border:1px solid #8d99c655;background:linear-gradient(145deg,#34405b,#26354a);padding:14px;border-radius:14px;transition:transform .18s,border-color .18s}.toolcard:hover{transform:translateY(-2px);border-color:#b0a5ef}.toolcard b{display:block;color:#f0edff;margin:8px 0 2px}.toolcard small{color:#b9c6df}.toolicon{display:grid;place-items:center;width:30px;height:30px;border-radius:10px;background:#685a9d;color:#eee5ff}.toolcard:nth-child(3n) .toolicon{background:#965b54}.toolcard:nth-child(3n+1) .toolicon{background:#4a6fa2}@media(prefers-reduced-motion:reduce){.toolcard{transition:none}}
</style></head><body><main><div class="tag">AEGIS / WORKSPACE</div><h1>Local utilities</h1><p>Useful tools that work in this page. Your input is not sent to an AEGIS service.</p><div class="nav"><button type="button" data-open="security">Security dashboard</button><button type="button" data-open="network">Network tools</button></div><section class="card" style="margin-top:24px"><h2>Network and investigation</h2><p>Each card opens its GUI. Tests run only when you choose Run and must target systems you are authorized to examine.</p><div class="toolgrid" id="networkCards"></div></section><div class="grid"><section class="card"><h2>Password generator</h2><p>Generate a random password locally using your system's Web Crypto random generator.</p><div class="row"><label for="length">Length</label><input id="length" type="number" min="12" max="128" value="24"></div><div class="checks"><label><input id="upper" type="checkbox" checked> Uppercase</label><label><input id="lower" type="checkbox" checked> Lowercase</label><label><input id="digits" type="checkbox" checked> Numbers</label><label><input id="symbols" type="checkbox" checked> Symbols</label></div><div class="row"><button class="primary" id="generate" type="button">Generate</button><button id="copyPassword" type="button">Copy</button><button id="clearPassword" type="button">Clear</button></div><input id="password" type="text" readonly aria-label="Generated password" autocomplete="off" spellcheck="false"><div id="passwordMessage" class="feedback" role="status"></div><div class="note">Not stored by AEGIS. The clipboard, other software, or someone viewing your screen may expose the result; use a trusted password manager.</div></section><section class="card"><h2>Random UUID</h2><p>Generate a random version 4 UUID locally.</p><div class="row"><button class="primary" id="uuidButton" type="button">Generate UUID</button><button id="copyUuid" type="button">Copy</button></div><input id="uuid" type="text" readonly aria-label="Generated UUID" spellcheck="false"><div id="uuidMessage" class="feedback" role="status"></div><div class="note">Uses Web Crypto. Generation stops if a secure random source is unavailable.</div></section><section class="card wide"><h2>Text converter</h2><p>Encode or decode URL components and UTF-8 Base64, or format JSON. Conversion is local and does not encrypt the text.</p><textarea id="text" aria-label="Text to convert" placeholder="Enter text here" spellcheck="false"></textarea><div class="row"><button id="urlEncode" type="button">URL encode</button><button id="urlDecode" type="button">URL decode</button><button id="base64Encode" type="button">Base64 encode</button><button id="base64Decode" type="button">Base64 decode</button><button id="formatJson" type="button">Format JSON</button><button id="clearText" type="button">Clear</button></div><textarea id="result" class="output" aria-label="Converted text" readonly spellcheck="false"></textarea><div class="row"><button id="copyResult" type="button">Copy result</button></div><div id="textMessage" class="feedback" role="status"></div></section></div></main><script>
const $=id=>document.getElementById(id);const networkTools=['Ping','Traceroute','DNS Lookup','Reverse DNS','TCP Test','HTTP Inspector','TLS Viewer','Connections','Interfaces','Routing Table','DNS Cache','Subnet Calculator','URL Parser','Public IP'];networkTools.forEach((name,index)=>{const b=document.createElement('button');b.type='button';b.className='toolcard';const icon=document.createElement('span');icon.className='toolicon';icon.textContent=name[0];const title=document.createElement('b');title.textContent=name;const sub=document.createElement('small');sub.textContent='Open tool';b.append(icon,title,sub);b.onclick=()=>chrome.webview.postMessage(JSON.stringify({action:'networkTool',index}));$('networkCards').appendChild(b)});function notify(id,text,error=false){const e=$(id);e.textContent=text;e.className='feedback'+(error?' error':'')}function copy(field,status){const el=$(field);if(!el.value){notify(status,'Nothing to copy.',true);return}el.focus();el.select();let ok=false;try{ok=document.execCommand('copy')}catch(_){}notify(status,ok?'Copied. Remember that clipboard contents may be visible to other software.':'Copy was blocked. Press Ctrl+C to copy the selected text.',!ok)}
function randomIndex(n){if(!globalThis.crypto||!crypto.getRandomValues)throw new Error('Secure randomness is unavailable.');if(n<1||n>4294967296)throw new Error('Invalid random range.');const limit=Math.floor(4294967296/n)*n;const a=new Uint32Array(1);do{crypto.getRandomValues(a)}while(a[0]>=limit);return a[0]%n}
$('generate').onclick=()=>{try{const len=Number($('length').value);if(!Number.isInteger(len)||len<12||len>128)throw new Error('Choose a length from 12 to 128.');const groups=[];if($('upper').checked)groups.push('ABCDEFGHIJKLMNOPQRSTUVWXYZ');if($('lower').checked)groups.push('abcdefghijklmnopqrstuvwxyz');if($('digits').checked)groups.push('0123456789');if($('symbols').checked)groups.push('!#$%&*+-=?@_');if(!groups.length)throw new Error('Select at least one character group.');const all=groups.join('');const result=groups.map(g=>g[randomIndex(g.length)]);while(result.length<len)result.push(all[randomIndex(all.length)]);for(let i=result.length-1;i>0;i--){const j=randomIndex(i+1);[result[i],result[j]]=[result[j],result[i]]}$('password').value=result.join('');notify('passwordMessage','Generated locally.')}catch(e){$('password').value='';notify('passwordMessage',e.message,true)}};$('copyPassword').onclick=()=>copy('password','passwordMessage');$('clearPassword').onclick=()=>{$('password').value='';notify('passwordMessage','Cleared from this page. Clipboard was not cleared.')};
$('uuidButton').onclick=()=>{try{if(!globalThis.crypto||!crypto.getRandomValues)throw new Error('Secure randomness is unavailable.');const b=new Uint8Array(16);crypto.getRandomValues(b);b[6]=(b[6]&15)|64;b[8]=(b[8]&63)|128;const h=Array.from(b,x=>x.toString(16).padStart(2,'0')).join('');$('uuid').value=h.slice(0,8)+'-'+h.slice(8,12)+'-'+h.slice(12,16)+'-'+h.slice(16,20)+'-'+h.slice(20);notify('uuidMessage','Generated locally.')}catch(e){$('uuid').value='';notify('uuidMessage',e.message,true)}};$('copyUuid').onclick=()=>copy('uuid','uuidMessage');
function convert(fn){try{$('result').value=fn($('text').value);notify('textMessage','Converted locally.')}catch(_){$('result').value='';notify('textMessage','Could not convert: check the input format.',true)}}$('urlEncode').onclick=()=>convert(encodeURIComponent);$('urlDecode').onclick=()=>convert(decodeURIComponent);$('base64Encode').onclick=()=>convert(s=>{const bytes=new TextEncoder().encode(s);let binary='';for(const b of bytes)binary+=String.fromCharCode(b);return btoa(binary)});$('base64Decode').onclick=()=>convert(s=>{const binary=atob(s.trim());return new TextDecoder('utf-8',{fatal:true}).decode(Uint8Array.from(binary,c=>c.charCodeAt(0)))});$('formatJson').onclick=()=>convert(s=>JSON.stringify(JSON.parse(s),null,2));$('clearText').onclick=()=>{$('text').value='';$('result').value='';notify('textMessage','Cleared from this page.')};$('copyResult').onclick=()=>copy('result','textMessage');document.querySelectorAll('[data-open]').forEach(b=>b.onclick=()=>chrome.webview.postMessage(JSON.stringify({action:b.dataset.open})));
</script></body></html>)AEGIS";
}

std::string downloadsPage() {
    return R"AEGIS(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Downloads</title><style>
*{box-sizing:border-box}body{margin:0;min-height:100vh;font-family:Segoe UI,system-ui,sans-serif;color:#eaf5f5;background:radial-gradient(ellipse at 12% 0%,#193d46,transparent 44%),linear-gradient(145deg,#0a151e,#14212b);color-scheme:dark}.wrap{max-width:1000px;margin:auto;padding:48px 32px}.eyebrow{color:#7dd9d1;font-size:11px;font-weight:700;letter-spacing:.2em}.top{display:flex;align-items:center;justify-content:space-between;gap:18px}h1{font-size:38px;letter-spacing:-.04em;margin:12px 0 5px}p{color:#a0b7bb;margin:0;line-height:1.5;font-size:13px}.card{margin-top:26px;padding:24px;border-radius:18px;border:1px solid rgba(163,220,217,.16);background:rgba(30,48,58,.54);backdrop-filter:blur(18px);box-shadow:0 18px 60px rgba(0,0,0,.14)}h2{font-size:14px;margin:0 0 18px}.row{padding:16px 0;border-top:1px solid rgba(160,211,209,.1)}.row:first-of-type{border-top:0}.heading{display:flex;justify-content:space-between;gap:12px}.name{overflow-wrap:anywhere;font-size:14px;font-weight:600}.state{font-size:11px;color:#8de2da;white-space:nowrap}.details{font-size:12px;color:#a4bac0;line-height:1.8;margin-top:7px;overflow-wrap:anywhere}.progress{height:5px;margin-top:12px;background:#334852;border-radius:10px;overflow:hidden}.progress span{display:block;height:100%;background:#79ddd5;border-radius:10px;transition:width .35s ease}.buttons{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}button{font:12px Segoe UI,sans-serif;cursor:pointer;color:#d2e9e8;border:1px solid #42616a;background:#263e49;border-radius:9px;padding:8px 12px}button:hover{background:#34545c}button:focus-visible{outline:2px solid #9ff4ec;outline-offset:2px}.muted{color:#95adb1;font-size:13px}.notice{font-size:11px;color:#90aaad;margin-top:22px}@media(max-width:600px){.wrap{padding:30px 20px}.card{padding:18px}.heading{display:block}.state{display:block;margin-top:5px}}@media(prefers-reduced-motion:reduce){*{transition:none!important}}
</style></head><body><main class="wrap"><div class="top"><div><div class="eyebrow">AEGIS / LIBRARY</div><h1>Downloads</h1><p>View transfers and manage active downloads.</p></div></div><section class="card"><h2>Current session</h2><div id="current" class="muted">Waiting for downloads...</div></section><section class="card"><h2>Earlier downloads</h2><div id="history" class="muted">Waiting for download history...</div></section><p class="notice">Speed is an approximate transfer rate, calculated from received bytes while this page is open. Rates reflect this transfer, not total internet bandwidth. Remove from list keeps the file. Files are never opened automatically.</p></main><script>
const send=(action,data={})=>chrome.webview.postMessage(JSON.stringify({action,...data}));const previous=new Map();const bytes=n=>{if(!Number.isFinite(n)||n<0)return 'Unknown size';const u=['B','KB','MB','GB','TB'];let i=0;while(n>=1024&&i<u.length-1){n/=1024;i++}return (i?n.toFixed(n>=10?1:2):Math.round(n))+' '+u[i]};const filename=p=>p.split(/[\\/]/).pop()||p;function addText(parent,tag,cls,text){const el=document.createElement(tag);el.className=cls;el.textContent=text;parent.appendChild(el);return el}function control(parent,label,index,command){const b=addText(parent,'button','',label);b.type='button';b.addEventListener('click',()=>send('downloadControl',{index,command}));}
chrome.webview.addEventListener('message',e=>{const m=e.data;if(!m||m.kind!=='downloads')return;const now=performance.now();const current=document.getElementById('current');current.replaceChildren();if(!m.active.length)current.textContent='No downloads in this session.';for(const d of m.active){const row=addText(current,'div','row','');const heading=addText(row,'div','heading','');addText(heading,'span','name',filename(d.path));let state=d.state===1?'Completed':d.state===2?'Canceled':d.state===3?'Interrupted':d.paused?'Paused':'Downloading';addText(heading,'span','state',state);const old=previous.get(d.index);let speed='Calculating speed';if(d.state===0&&!d.paused&&old&&now>old.time&&d.received>=old.bytes)speed=bytes((d.received-old.bytes)*1000/(now-old.time))+'/s';previous.set(d.index,{bytes:d.received,time:now});let detail=bytes(d.received)+' / '+bytes(d.total);if(d.state===0&&!d.paused)detail+='  \u00b7  '+speed;addText(row,'div','details',detail+'\n'+d.path+(d.sha256?'\nSHA-256: '+d.sha256:'' )).style.whiteSpace='pre-wrap';if(d.total>0){const progress=addText(row,'div','progress','');const bar=addText(progress,'span','','');bar.style.width=Math.max(0,Math.min(100,d.received/d.total*100))+'%'}const controls=addText(row,'div','buttons','');control(controls,'Show in folder',d.index,'folder');if(d.state===0){control(controls,d.paused?'Resume':'Pause',d.index,d.paused?'resume':'pause');control(controls,'Cancel',d.index,'cancel')}else control(controls,'Remove from list',d.index,'remove')}const history=document.getElementById('history');history.replaceChildren();if(!m.history.length)history.textContent='No earlier downloads to show.';for(const d of m.history){const row=addText(history,'div','row','');const head=addText(row,'div','heading','');addText(head,'span','name',filename(d.path));addText(head,'span','state',d.status||'Recorded');const detail=addText(row,'div','details',bytes(d.size)+'\n'+d.path+(d.sha256?'\nSHA-256: '+d.sha256:''));detail.style.whiteSpace='pre-wrap';const buttons=addText(row,'div','buttons','');for(const [label,command] of [['Show in folder','folder'],['Remove from list','remove']]){const button=addText(buttons,'button','',label);button.type='button';button.onclick=()=>send('downloadHistoryControl',{index:d.index,path:d.path,command})}}});send('downloadsRefresh');setInterval(()=>send('downloadsRefresh'),1000);
</script></body></html>)AEGIS";
}

std::string settingsPage(const Settings& s) {
    std::string engines;
    for (const auto& e : searchEngines()) {
        engines += "<option value=\"" + html::escape(e.id) + "\"" +
                   (e.id == s.searchEngineId ? " selected" : "") + ">" +
                   html::escape(e.name) + "</option>";
    }
    auto opt = [](int value, int current, const char* label) {
        return std::string("<option value=\"") + std::to_string(value) + "\"" +
               (value == current ? " selected" : "") + ">" + label + "</option>";
    };

    std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>";
    h += kCss;
    h += "</style></head><body><div class=\"wrap\">";
    h += "<h1>Settings</h1><div class=\"sub\">Click Save settings to apply your changes. "
         "Settings marked (restart) apply after restarting AEGIS.</div>";

    h += "<label>Home page</label><input type=\"text\" id=\"homepage\" value=\"" +
         html::escape(s.homepage) + "\">";
    h += "<label>Search engine</label><select id=\"searchEngineId\">" + engines + "</select>";
    h += "<label>Toolbar order (comma separated; omit a button to hide it)</label>"
         "<input type=\"text\" id=\"toolbarOrder\" value=\"" + html::escape(s.toolbarOrder) +
         "\"><div class=\"note\">Available: back, forward, reload, home, address, security, downloads. "
         "Keep address in the list. The menu remains visible.</div>";
    h += "<label>Download folder (empty = Downloads folder)</label><input type=\"text\" "
         "id=\"downloadDir\" value=\"" + html::escape(s.downloadDir) + "\">";

    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"httpsFirst\"") +
         (s.httpsFirst ? " checked" : "") + "><span>HTTPS-first navigation</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"blockThirdPartyCookies\"") +
         (s.blockThirdPartyCookies ? " checked" : "") +
         "><span>Block third-party cookies (restart)</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"trackingProtection\"") +
         (s.trackingProtection ? " checked" : "") +
         "><span>Tracking protection (block known trackers)</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"dnsOverHttps\"") +
         (s.dnsOverHttps ? " checked" : "") +
         "><span>DNS over HTTPS via Cloudflare (restart)</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"restoreSession\"") +
         (s.restoreSession ? " checked" : "") + "><span>Restore session on startup</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"devToolsEnabled\"") +
         (s.devToolsEnabled ? " checked" : "") + "><span>Enable developer tools</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"confirmExternalApps\"") +
         (s.confirmExternalApps ? " checked" : "") +
         "><span>Confirm before opening external applications</span></div>";
    h += std::string("<div class=\"row\"><input type=\"checkbox\" id=\"clearCacheOnStart\"") +
         (s.clearCacheOnStart ? " checked" : "") +
         "><span>Clear browser cache on startup</span></div>";

    h += "<label>Referrer policy</label><select id=\"referrerPolicy\">" +
         opt(0, s.referrerPolicy, "Default (send full URL)") +
         opt(1, s.referrerPolicy, "Strict (origin only, cross-origin)") +
         opt(2, s.referrerPolicy, "Never send Referer") + "</select>";
    h += "<label>WebRTC privacy (restart)</label><select id=\"webrtcPolicy\">" +
         opt(0, s.webrtcPolicy, "Allow") +
         opt(1, s.webrtcPolicy, "Hide local IP addresses") +
         opt(2, s.webrtcPolicy, "Block WebRTC") + "</select>";
    h += "<label>User agent override (restart, empty = default)</label><input type=\"text\" "
         "id=\"userAgentOverride\" value=\"" + html::escape(s.userAgentOverride) + "\">";

    h += "<div class=\"btnrow\"><button id=\"save\">Save settings</button></div>";
    h += "<label>Data</label><div class=\"btnrow\">"
         "<button id=\"clearHistory\">Clear history</button>"
         "<button id=\"clearCookies\">Clear all cookies</button>"
         "<button id=\"exportBookmarks\">Export bookmarks</button>"
         "<button id=\"importBookmarks\">Import bookmarks</button>"
         "<button id=\"deleteAllData\" class=\"danger\">Delete all AEGIS data</button></div>";
    h += "<div class=\"note\">AEGIS stores its profile in %LOCALAPPDATA%\\AEGIS\\Profile. "
         "The session file is encrypted with Windows DPAPI. AEGIS collects no telemetry "
         "and has no accounts.</div>";
    h += "</div><script>";
    h += "const $=id=>document.getElementById(id);";
    h += "const send=(a,extra)=>chrome.webview.postMessage(JSON.stringify(Object.assign({action:a},extra||{})));";
    h += "$('save').onclick=()=>send('saveSettings',{settings:{"
         "homepage:$('homepage').value,searchEngineId:$('searchEngineId').value,"
         "toolbarOrder:$('toolbarOrder').value,"
         "downloadDir:$('downloadDir').value,httpsFirst:$('httpsFirst').checked,"
         "blockThirdPartyCookies:$('blockThirdPartyCookies').checked,"
         "trackingProtection:$('trackingProtection').checked,"
         "dnsOverHttps:$('dnsOverHttps').checked,restoreSession:$('restoreSession').checked,"
         "devToolsEnabled:$('devToolsEnabled').checked,"
         "confirmExternalApps:$('confirmExternalApps').checked,"
         "clearCacheOnStart:$('clearCacheOnStart').checked,"
         "referrerPolicy:parseInt($('referrerPolicy').value),"
         "webrtcPolicy:parseInt($('webrtcPolicy').value),"
         "userAgentOverride:$('userAgentOverride').value}});";
    h += "$('clearHistory').onclick=()=>send('clearHistory');";
    h += "$('clearCookies').onclick=()=>send('clearCookies');";
    h += "$('exportBookmarks').onclick=()=>send('exportBookmarks');";
    h += "$('importBookmarks').onclick=()=>send('importBookmarks');";
    h += "$('deleteAllData').onclick=()=>send('deleteAllData');";
    h += "</script></body></html>";
    return h;
}

std::string errorPage(const std::wstring& url, int webError, const std::string& description) {
    std::string u = win::toUtf8(url);
    bool isHttps = u.rfind("https://", 0) == 0;
    std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>";
    h += kCss;
    h += "</style></head><body><div class=\"wrap\">";
    h += "<div class=\"errbox\"><h2>This site can't be reached</h2>";
    h += "<div>" + html::escape(description) + "</div>";
    h += "<div class=\"url\">" + html::escape(u) + " &middot; error " +
         std::to_string(webError) + "</div>";
    h += "<div class=\"btnrow\">"
         "<button id=\"retry\">Reload</button>";
    if (isHttps) h += "<button id=\"http\">Try HTTP version</button>";
    h += "<button id=\"sec\">Open security dashboard</button></div>";
    h += "<div class=\"note\">AEGIS never bypasses certificate validation. If this was a "
         "certificate error, check the security dashboard for details.</div>";
    h += "</div></div><script>";
    h += "const send=(a,extra)=>chrome.webview.postMessage(JSON.stringify(Object.assign({action:a},extra||{})));";
    h += "document.getElementById('retry').onclick=()=>send('retry');";
    h += "const hb=document.getElementById('http');if(hb)hb.onclick=()=>send('openHttp',{url:" +
         html::jsString(u) + "});";
    h += "document.getElementById('sec').onclick=()=>send('security');";
    h += "</script></body></html>";
    return h;
}

std::string helpPage() {
    std::string h = "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>";
    h += kCss;
    h += "</style></head><body><div class=\"wrap\">";
    h += "<h1>Keyboard shortcuts</h1><div class=\"sub\">AEGIS Browser</div><table>";
    const char* rows[][2] = {
        {"Ctrl+T", "New tab"}, {"Ctrl+W", "Close tab"}, {"Ctrl+Shift+T", "Reopen closed tab"},
        {"Ctrl+Tab / Ctrl+PageDown", "Next tab"}, {"Ctrl+Shift+Tab / Ctrl+PageUp", "Previous tab"},
        {"Ctrl+1..8, Ctrl+9", "Go to tab"}, {"Ctrl+L / F6", "Focus address bar"},
        {"Ctrl+R / F5", "Reload"}, {"Esc", "Stop loading / exit full screen"},
        {"Alt+Left / Alt+Right", "Back / forward"}, {"Ctrl+D", "Bookmark this page"},
        {"Ctrl+F", "Find in page"}, {"Ctrl+Plus / Ctrl+Minus / Ctrl+0", "Zoom in / out / reset"},
        {"Ctrl+Shift+N", "New private window"}, {"Ctrl+H", "History panel"},
        {"Ctrl+J", "Downloads panel"}, {"Ctrl+Shift+O", "Bookmarks panel"},
        {"Ctrl+Shift+S", "Security dashboard"}, {"F11", "Full screen"},
        {"Ctrl+Shift+W", "Close window"},
    };
    for (auto& r : rows) {
        h += "<tr><td>" + html::escape(r[0]) + "</td><td>" + html::escape(r[1]) + "</td></tr>";
    }
    h += "</table></div></body></html>";
    return h;
}

std::string errorDescription(int webError) {
    switch (webError) {
        case 1: return "The certificate does not match the site name.";
        case 2: return "The site's certificate has expired.";
        case 3: return "The site's certificate has been revoked.";
        case 4: return "The site's certificate is invalid.";
        case 5: return "The certificate was issued by an untrusted authority.";
        case 6: return "No internet connection.";
        case 7: return "The connection was aborted.";
        case 8: return "The connection was reset.";
        case 9: return "The server refused the connection.";
        case 10: return "The connection failed.";
        case 11: return "The site's DNS name could not be resolved.";
        case 12: return "The connection timed out.";
        case 13: return "The host is unreachable.";
        case 14: return "The server returned a client error.";
        case 15: return "The server returned a server error.";
        case -1: return "The browser process crashed.";
        case -2: return "The page renderer crashed.";
        default: return "Navigation failed (error " + std::to_string(webError) + ").";
    }
}

} // namespace aegis::pages
