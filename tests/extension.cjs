// Exercise both browser event models without touching a user's browser profile.
const assert = require("node:assert/strict");
const vm = require("node:vm");
const fs = require("node:fs");
const {setImmediate: tick} = require("node:timers/promises");
const source = fs.readFileSync("extension/background.js", "utf8");
const policy = fs.readFileSync("extension/download-url.js", "utf8");
const url = "https://cdn.example.test/download?id=1";
const boundary = url.padEnd(16384, "a");
const unsupported = ["ftp://example.test/a.zip", "ftps://example.test/a.zip", "sftp://example.test/a.zip",
  "file:///a.zip", "data:text/plain,test", "blob:https://example.test/test", "https://x:y@test/a.zip",
  boundary + "b", "https://example.test/" + "文".repeat(1900)];
const event = () => ({addListener(f) { this.fire = f; }, hasListener(f) { return this.fire === f; }});

function browser(chromium) {
  const prefs = {consent: true, enabled: true, earlySites: ["cdn.example.test"]};
  const store = {
    async get() { return {...prefs}; },
    async remove(key) { delete prefs[key]; },
    async set(changes) { Object.assign(prefs, changes); }
  };
  const calls = [], items = new Map(), ports = [];
  const downloads = {
    onCreated:event(), onChanged:event(), onDeterminingFilename:chromium ? event() : null,
    async search({id}) { return [items.get(id)]; },
    async pause(id) {
      const item = items.get(id);
      item.paused = true;
      if (!chromium) {
        item.state = "interrupted";
        item.error = "USER_CANCELED";
        downloads.onChanged.fire({id, state:{current:"interrupted"}, paused:{current:true}});
      }
      calls.push("pause" + id);
    },
    async resume(id) { items.get(id).paused = false; calls.push("resume" + id); },
    async cancel(id) {
      calls.push("cancel" + id);
      Object.assign(items.get(id), {paused:chromium, canResume:false, state:"interrupted", error:"USER_CANCELED"});
    },
    async erase(query) {
      assert.deepEqual(Object.keys(query), ["id"]);
      calls.push("erase" + query.id);
      items.delete(query.id);
    },
    async download({url}) { calls.push("download " + url); }
  };
  const api = {
    downloads, storage:{local:store,session:store}, i18n:{getMessage:k=>k},
    action:{setBadgeText(){},setBadgeBackgroundColor(){},setTitle(){}},
    contextMenus:{onClicked:event()}, permissions:{onAdded:event(),contains:async()=>true},
    webRequest:{onHeadersReceived:event(),onErrorOccurred:event()},
    runtime:{id:"rivulo",getURL:path=>"extension://rivulo/"+path,getManifest:()=>chromium ? {} : {browser_specific_settings:{gecko:{}}},
      async sendNativeMessage() { return {protocol:1}; },
      onMessage:event(),onInstalled:event(),connectNative(){
      const port = {onMessage:event(),onDisconnect:event(),disconnect(){},
        postMessage(data) { this.last=data; }};
      ports.push(port);
      return port;
    }}
  };
  const ctx = {chrome:api,URL,clearTimeout,setTimeout:(fn,ms)=>setTimeout(fn,ms).unref()};
  vm.createContext(ctx);
  if (chromium) ctx.importScripts = file => {
    assert.equal(file,"download-url.js");
    vm.runInContext(policy,ctx);
  };
  else vm.runInContext(policy,ctx);
  vm.runInContext(source,ctx);
  function create(id, extra={}) {
    const item={id,url,state:"in_progress",paused:false,danger:"safe",filename:"/private/a.txt",totalBytes:42,bytesReceived:10,...extra};
    items.set(id,item);
    if (!chromium) return downloads.onCreated.fire({...item});
    return new Promise(resolve=>downloads.onDeterminingFilename.fire({...item},resolve));
  }
  return {create,api,calls,ports,prefs,items};
}

async function checkCompatibility() {
  const {api} = browser(true);
  const fields = {};
  const document = {
    documentElement: {}, querySelectorAll: () => [],
    getElementById(id) {
      return fields[id] ??= {dataset:{}, querySelector(){return this;}, setAttribute(){}, replaceChildren(){}};
    }
  };
  api.i18n.getUILanguage = () => "en";
  api.storage.onChanged = event();
  api.runtime.getManifest = () => ({version:"1.2.3"});
  let reply = {protocol:1, running:true, version:"2.1.0"};
  api.runtime.sendNativeMessage = async () => reply;
  let dismiss;
  vm.runInNewContext(policy + "\n" + fs.readFileSync("extension/popup.js", "utf8"), {
    chrome:api, document, URL, clearTimeout(){ dismiss = null; }, setTimeout(fn){ dismiss = fn; }
  });
  await tick();
  assert.equal(fields.connection.textContent, "ready");
  reply.running = false;
  await fields.check.onclick();
  assert.equal(fields.connection.textContent, "offline");
  reply = {protocol:2, running:true, version:"1.2.3"};
  await fields.check.onclick();
  assert.equal(fields.connection.textContent, "unavailable");
  assert.equal(fields.result.textContent, "legacy");
  dismiss();
  assert.equal(fields.result.textContent, "");
  const sent = [];
  api.runtime.sendMessage = async request => { sent.push(request.url); return "queued"; };
  for (const raw of [...unsupported, "https://", "http:missing-host"]) {
    document.getElementById("url").value = raw;
    await fields.manual.onsubmit({preventDefault(){}});
    assert.equal(fields.result.textContent, "invalid");
  }
  fields.url.value = boundary;
  await fields.manual.onsubmit({preventDefault(){}});
  assert.deepEqual(sent, [boundary]);
}

async function checkBypass() {
  for (const chromium of [true, false]) {
    const {prefs, calls, ports, create} = browser(chromium);
    prefs.skipNext = true;
    let id = 0;
    for (const raw of unsupported) {
      await create(++id, {url:raw});
      await create(++id, {finalUrl:raw});
      await create(++id, {url:raw, finalUrl:url});
    }
    await tick();
    assert.equal(prefs.skipNext,true);
    assert.deepEqual(calls,[]);
    assert.equal(ports.length,0);
  }

  const {api} = browser(true);
  api.extension = {inIncognitoContext:false};
  api.storage.onChanged = event();
  const sent = [], location = new URL("https://example.test/");
  api.runtime.sendMessage = async msg => { sent.push(msg.url); };
  class Anchor extends URL {
    getAttribute() { return this.href; }
    hasAttribute(name) { return name === "download"; }
  }
  const window = {addEventListener(name,handler){this[name]=handler;}};
  vm.runInNewContext(policy + "\n" + fs.readFileSync("extension/links.js","utf8"),
    {chrome:api, window, location, HTMLAnchorElement:Anchor, URL});
  await tick();
  function click(raw) {
    let prevented = false;
    window.click({isTrusted:true,cancelable:true,button:0,composedPath:()=>[new Anchor(raw)],
      preventDefault(){prevented=true;}});
    return prevented;
  }
  for (const raw of unsupported) assert.equal(click(raw),false);
  const direct = "https://example.test/a.zip?source=ftp://other.test";
  assert.equal(click(direct),true);
  assert.deepEqual(sent,[direct]);
}

async function main() {
  await checkCompatibility();
  await checkBypass();
  const {create,api,ports,calls,prefs,items}=browser(true);
  for (const p of [{incognito:true},{danger:"uncommon"},{mime:"text/html"},{paused:true},
                   {url:"blob:https://example.test/test"},{byExtensionId:"other"},{url:"https://x:y@test/"}])
    await create(1,p);
  prefs.domains=["example.test"];
  await create(1);
  prefs.domains=["ample.test"];
  prefs.consent=false;
  await create(1);
  assert.deepEqual(calls,[]);
  prefs.consent=true;
  prefs.skipNext=true;
  const pair=Promise.all([create(1),create(2),create(3)]);
  await tick();
  assert.equal(ports.length,1);
  assert.equal(ports[0].last.name,"a.txt");
  assert.equal(ports[0].last.launch,true);
  assert.equal(ports[0].last.size,42);
  await ports[0].onMessage.fire({status:"verify"});
  assert.equal(ports[0].last.holding,true);
  ports[0].onMessage.fire({status:"accepted"});
  await pair;
  assert.deepEqual(calls.sort(),["cancel2","cancel3","erase2","erase3","pause2","pause3"]);
  const changed=create(4);
  await tick();
  items.get(4).paused=false;
  api.downloads.onChanged.fire({id:4,paused:{current:false}});
  await changed;
  assert.equal(calls.at(-1),"pause4");
  const failed=create(5);
  await tick();
  ports.at(-1).onDisconnect.fire();
  await failed;
  assert.equal(calls.at(-1),"resume5");

  const closed=create(10);
  await tick();
  ports.at(-1).onMessage.fire({status:"cancelled"});
  await closed;
  assert.deepEqual(calls.slice(-2),["cancel10","erase10"]);
  const disconnected=create(11);
  await tick();
  ports.at(-1).onMessage.fire({status:"pending"});
  ports.at(-1).onDisconnect.fire();
  await disconnected;
  assert.deepEqual(calls.slice(-2),["cancel11","erase11"]);
  const returned=create(12);
  await tick();
  ports.at(-1).onMessage.fire({status:"pending"});
  ports.at(-1).onMessage.fire({status:"returned"});
  await returned;
  assert.equal(calls.at(-1),"resume12");
  for (const [id,cancel] of [
    [13,async()=>{ throw Error("cancel failed"); }],
    [14,async()=>Object.assign(items.get(14), {paused:false,state:"complete"})],
    [15,async()=>Object.assign(items.get(15), {paused:false,state:"interrupted",error:"NETWORK_FAILED"})],
    [16,async()=>Object.assign(items.get(16), {paused:true,canResume:true,state:"interrupted",error:"USER_CANCELED"})]
  ]) {
    api.downloads.cancel=cancel;
    const action=create(id);
    await tick();
    ports.at(-1).onMessage.fire({status:"accepted"});
    await action;
    assert.equal(calls.at(-1),"pause"+id);
    assert.ok(items.has(id));
  }

  const direct=browser(true);
  const sender={id:"rivulo",tab:{},frameId:0,url:"https://example.test/"};
  const click={op:"linkClick",url,name:"../unsafe.zip"};
  const send=direct.api.runtime.onMessage.fire;
  for (const bad of [{tab:{incognito:true}},{frameId:2},{id:"other"}])
    assert.equal(send(click,{...sender,...bad},()=>{}),undefined);
  assert.equal(send({op:"send",url},sender,()=>{}),undefined);
  for (const status of ["accepted","cancelled","returned"]) {
    const answer=new Promise(resolve=>send(click,sender,resolve));
    await tick();
    const port=direct.ports.at(-1);
    assert.equal(port.last.op,"review");
    assert.equal(port.last.name,"");
    assert.deepEqual(direct.calls,[]);
    port.onMessage.fire({status:"pending"});
    port.onMessage.fire({status});
    await answer;
  }
  assert.deepEqual(direct.calls,["download "+url]);
  const panel={id:"rivulo",url:"extension://rivulo/popup.html"};
  const resource={op:"resource",url};
  assert.equal(send(resource,sender,()=>{}),undefined);
  direct.prefs.enabled=false;
  direct.prefs.skipNext=true;
  for (const status of ["offline","cancelled","accepted","returned"]) {
    const answer=new Promise(resolve=>send(resource,panel,resolve));
    await tick();
    direct.ports.at(-1).onMessage.fire({status});
    assert.equal(await answer,status);
    assert.equal(direct.prefs.skipNext,true);
    assert.equal(direct.calls.length,status==="returned" ? 2 : 1);
  }

  const ff=browser(false);
  await tick();
  const headers=ff.api.webRequest.onHeadersReceived;
  const response={url,requestId:"a",method:"GET",statusCode:200,responseHeaders:[
    {name:"Content-Disposition",value:"attachment; filename*=UTF-8''test%20file.txt"},
    {name:"Content-Length",value:"123"}]};
  await headers.fire({...response,incognito:true});
  assert.equal(ff.ports.length,0);
  await headers.fire({...response,url:"https://other.test/file"});
  await headers.fire({...response,url:boundary+"b"});
  assert.equal(ff.ports.length,0);
  const review=headers.fire(response);
  await tick();
  assert.equal(ff.ports[0].last.name,"test file.txt");
  assert.equal(ff.ports[0].last.size,123);
  await ff.ports[0].onMessage.fire({status:"verify"});
  assert.equal(ff.ports[0].last.holding,true);
  ff.ports[0].onMessage.fire({status:"returned"});
  assert.equal((await review).cancel,undefined);
  ff.create(6);
  await tick();
  assert.deepEqual(ff.calls,[]);
  const confirm=headers.fire({...response,requestId:"b"});
  await tick();
  ff.ports[1].onMessage.fire({status:"accepted"});
  assert.equal((await confirm).cancel,true);
  await headers.fire({...response,requestId:"c",method:"POST"});
  ff.create(7);
  await tick();
  assert.deepEqual(ff.calls,[]);
  ff.create(8);
  await new Promise(resolve=>setTimeout(resolve,150));
  await ff.ports[2].onMessage.fire({status:"verify"});
  assert.equal(ff.ports[2].last.holding,true);
  ff.ports[2].onMessage.fire({status:"returned"});
  await tick();
  assert.deepEqual(ff.calls,["pause8","resume8"]);
  ff.create(17);
  await new Promise(resolve=>setTimeout(resolve,150));
  ff.ports.at(-1).onMessage.fire({status:"cancelled"});
  await tick();
  assert.deepEqual(ff.calls.slice(-3),["pause17","cancel17","erase17"]);
  ff.api.runtime.sendNativeMessage=async()=>{throw Error("no host")};
  ff.create(9);
  await tick();
  assert.equal(ff.calls.at(-1),"erase17");
  const cancel=headers.fire({...response,requestId:"d"});
  await tick();
  ff.ports.at(-1).onMessage.fire({status:"cancelled"});
  assert.equal((await cancel).cancel,true);
  console.log("Extension handoff, filters, bypass, duplicate and Firefox fallback checks passed");
}
// The worker's long timeouts are unref'ed. Keep Node running across cleanup
// polls and fail if a mocked browser event never completes the handoff.
const deadline = setTimeout(() => { throw Error("Extension test timed out"); }, 15000);
main().catch(e=>{console.error(e);process.exitCode=1;}).finally(()=>clearTimeout(deadline));
