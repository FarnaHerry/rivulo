// Firefox loads the shared script from its background.scripts list.
if (typeof importScripts === "function") importScripts("download-url.js");
const api = globalThis.browser ?? chrome;
const host = "io.github.farnaherry.rivulo";
const message = key => api.i18n.getMessage(key);
const pending = new Map();
const capturing = new Set();
const reviews = new Map();
const held = new Map();
const fallback = new Map();
const once = api.storage.session ?? api.storage.local;
const firefox = !!api.runtime.getManifest().browser_specific_settings?.gecko;

function excluded(host, domains) {
  const normalized = host.toLowerCase().replace(/\.$/, "");
  return domains.some(d => normalized === d || normalized.endsWith("." + d));
}

// Serialize the read and removal of the single-use bypass even on concurrent downloads.
let decisions = Promise.resolve();
function eligible(item) {
  const choice = decisions.then(async () => {
    const {enabled, consent, domains = []} = await api.storage.local.get(["enabled", "consent", "domains"]);
    if (!enabled || !consent) return false;
    for (const url of [item.url, item.finalUrl, item.referrer].filter(Boolean)) {
      try { if (excluded(new URL(url).hostname, domains)) return false; } catch { return false; }
    }
    if ((await once.get("skipNext")).skipNext) {
      await once.remove("skipNext");
      await report("skipped");
      return false;
    }
    return true;
  });
  decisions = choice.catch(() => {});
  return choice;
}

async function report(status) {
  const error = ["error", "invalid", "legacy", "resumeFailed", "cancelFailed", "cleanupFailed"].includes(status);
  const text = error ? "!" : status === "waiting" ? "…" :
    ["queued", "accepted"].includes(status) ? "✓" : "";
  await Promise.all([
    api.storage.local.set({lastStatus: status}),
    api.action.setBadgeText({text}),
    api.action.setBadgeBackgroundColor({color: error ? "#b93838" : "#0968b7"}),
    api.action.setTitle({title: message(status)})
  ]).catch(() => {});
}

async function send(url) {
  if (!validLink(url)) {
    await report("invalid");
    return "invalid";
  }
  let status = "error";
  try {
    if ((await api.runtime.sendNativeMessage(host, {url, launch: true}))?.queued)
      status = "queued";
  } catch { /* No host or the browser blocked access. */ }
  await report(status);
  return status;
}

api.runtime.onInstalled.addListener(() => {
  api.contextMenus.create({
    id: "send", title: message("send"), contexts: ["link"],
    targetUrlPatterns: ["http://*/*", "https://*/*"]
  });
});

api.contextMenus.onClicked.addListener(({menuItemId, linkUrl}, tab) => {
  if (tab?.incognito) return;
  if (menuItemId === "send" && linkUrl) void send(linkUrl);
});

api.runtime.onMessage.addListener((request, sender, respond) => {
  if (sender.id !== api.runtime.id || sender.tab?.incognito) return;
  if (request?.op === "linkClick" && sender.tab && sender.frameId === 0 &&
      validLink(sender.url) && validLink(request.url)) {
    interceptLink(request, sender.url).then(respond);
  } else if (sender.url === api.runtime.getURL("popup.html") && validLink(request?.url)) {
    if (request.op === "send") send(request.url).then(respond);
    else if (request.op === "resource") interceptLink(request, "", true).then(respond);
    else return;
  } else return;
  return true;
});

function stopBrowser(status) {
  return status === "accepted" || status === "cancelled";
}

let clickId = 0;
async function interceptLink({url, name}, referrer, selected = false) {
  const id = "click-" + ++clickId;
  const item = {id, url, referrer};
  const filename = typeof name === "string" && /^[^\\/:*?"<>|\x00-\x1f\x7f]{1,240}$/.test(name) &&
    !/[. ]$/.test(name) ? name : "";
  let status;
  try {
    if (selected || await eligible(item)) {
      held.set(id, item);
      void report("waiting");
      status = await decide(item, url, filename, 0);
    }
  } catch { status = "error"; }
  finally { held.delete(id); }
  // A selected resource has no original browser action to restore.
  if (selected ? status === "returned" : !stopBrowser(status)) {
    // Downloads started by this extension are excluded from the pause fallback.
    try { await api.downloads.download(filename ? {url, filename} : {url}); }
    catch { status = "resumeFailed"; }
  }
  if (status) await report(status);
  return status;
}

// Before the host acknowledges the offer, a missing host leaves the browser
// in charge. Once pending, only an explicit return can start the browser.
function review(item, link, name, size) {
  return new Promise(resolve => {
    const port = api.runtime.connectNative(host);
    let offered = false;
    const timer = setTimeout(() => finish("error"), 160000);
    function finish(status) {
      if (pending.get(item.id) !== finish) return;
      pending.delete(item.id);
      clearTimeout(timer);
      port.disconnect();
      resolve(offered && status !== "returned" && status !== "accepted" ? "cancelled" : status);
    }
    pending.set(item.id, finish);
    port.onDisconnect.addListener(() => {
      void api.runtime.lastError;
      finish("error");
    });
    port.onMessage.addListener(async reply => {
      if (reply?.status === "pending") {
        offered = true;
        return;
      }
      if (reply?.status === "verify") {
        offered = true;
        try {
          const active = await current(item.id);
          const holding = typeof item.id === "string" ? held.get(item.id) === item :
            !!active && active.danger === "safe" && (active.finalUrl || active.url) === link;
          port.postMessage({holding});
        } catch { finish("error"); }
        return;
      }
      if (["accepted", "returned", "cancelled", "offline"].includes(reply?.status)) finish(reply.status);
      else finish(reply?.queued === false ? "legacy" : "error");
    });
    try { port.postMessage({op: "review", link, name, verify: true, launch: true,
      size: Number.isSafeInteger(size) && size > 0 ? size : 0}); }
    catch { finish("error"); }
  });
}

// If a user acts on the browser's download, relinquish it immediately.
api.downloads.onChanged.addListener(delta => {
  const finish = pending.get(delta.id);
  if (!finish) return;
  if (delta.paused?.current === false || delta.state?.current === "complete") finish("returned");
  else if (delta.state?.current === "interrupted")
    void current(delta.id).then(active => { if (!active) finish("returned"); }, () => finish("returned"));
});

async function current(id) {
  if (typeof id === "string") return held.get(id);
  const [item] = await api.downloads.search({id});
  // Firefox represents a successful pause as interrupted + paused, often
  // with USER_CANCELED. The paused flag distinguishes a real cancellation.
  return item?.paused && (item.state === "in_progress" ||
    (firefox && item.state === "interrupted")) ? item : null;
}

// Coalesce a double click only while the first decision is pending. Never
// retain URLs in storage or merge different query strings, sources or sizes.
async function decide(item, link, name, size) {
  const key = JSON.stringify([item.url, link, item.referrer, name, size]);
  const previous = reviews.get(key);
  if (previous && Date.now() - previous.start <= 1500) {
    return previous.answer;
  }
  const entry = {start: Date.now(), answer: review(item, link, name, size)};
  reviews.set(key, entry);
  try { return await entry.answer; }
  finally { if (reviews.get(key) === entry) reviews.delete(key); }
}

async function capture(item) {
  if (capturing.has(item.id)) return;
  capturing.add(item.id);
  try { await captureOnce(item); } finally { capturing.delete(item.id); }
}

function pageSave(mime) {
  return /^(text\/html|application\/xhtml\+xml|multipart\/related)(;|$)/i.test(mime || "");
}

// Firefox pause() cancels the transfer and relies on partial data to resume.
// Leave very small files and missing hosts alone, before touching the request.
async function firefoxReady(id) {
  try {
    const reply = await api.runtime.sendNativeMessage(host, {op: "ping"});
    if (reply?.protocol !== 1) throw Error();
  } catch {
    await report("error");
    return false;
  }
  for (let i = 0; i < 20; ++i) {
    await new Promise(resolve => setTimeout(resolve, 100));
    const [item] = await api.downloads.search({id});
    if (item?.state !== "in_progress" || item.paused || item.danger !== "safe") return false;
    if (item.bytesReceived > 0 && item.bytesReceived !== item.totalBytes) return true;
  }
  return false;
}

// Never erase by URL or touch the file. A cancellation can take a moment
// to become visible. Keep the entry if completion or another failure won.
async function eraseCancelled(id, link) {
  for (let i = 0; i < 10; ++i) {
    const [item] = await api.downloads.search({id});
    if (!item) return true;
    if (item.id !== id || (item.finalUrl || item.url) !== link || item.state === "complete") return false;
    // Chromium can keep paused=true on a terminal cancellation. Firefox
    // also reports USER_CANCELED for a live pause, so require it to unpause.
    const terminal = !item.paused || (!firefox && item.canResume === false);
    if (item.state === "interrupted" && terminal && item.error === "USER_CANCELED") {
      await api.downloads.erase({id});
      return true;
    }
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  return false;
}

async function captureOnce(item) {
  const link = item.finalUrl || item.url;
  if (item.state !== "in_progress" || item.paused || item.incognito || item.byExtensionId ||
      item.danger !== "safe" || !validLink(item.url) || !validLink(link)) return;
  const {id} = item;
  let paused = false;
  let status = "error";
  try {
    if (pageSave(item.mime) || consumeFallback(link) || !await eligible(item)) return;
    if (firefox && !await firefoxReady(id)) return;
    await api.downloads.pause(id);
    paused = true;
    const active = await current(id);
    if (!active) {
      if (firefox && (await api.downloads.search({id}))[0]?.state === "interrupted")
        await report("resumeFailed");
      return;
    }
    if (active.danger === "safe" && !pageSave(active.mime) && (active.finalUrl || active.url) === link) {
      void report("waiting");
      // The native host only receives a leaf name, never the browser's download directory.
      const name = (item.filename || active.filename || "").split(/[\\/]/).pop();
      status = await decide(item, link, name, active.totalBytes > 0 ? active.totalBytes : item.fileSize);
    } else status = "returned";
  } catch {
    // A small download may already have finished, or the host may be missing.
    if (!paused) return;
  }
  try {
    const active = await current(id);
    if (active && (active.finalUrl || active.url) === link) {
      if (stopBrowser(status)) {
        await api.downloads.cancel(id);
        if (!await eraseCancelled(id, link).catch(() => false)) status = "cleanupFailed";
      } else await api.downloads.resume(id);
    }
  } catch {
    status = stopBrowser(status) ? "cancelFailed" : "resumeFailed";
  }
  await report(status);
}

// If Firefox releases a held response, its subsequent onCreated event must
// not open another dialog or consume another single-use bypass.
function consumeFallback(link) {
  const set = fallback.get(link);
  if (!set?.size) return false;
  set.delete(set.values().next().value);
  if (!set.size) fallback.delete(link);
  return true;
}

function releaseResponse(link, id) {
  if (!fallback.has(link)) fallback.set(link, new Set());
  const set = fallback.get(link);
  set.add(id);
  setTimeout(() => {
    set.delete(id);
    if (set.size === 0 && fallback.get(link) === set) fallback.delete(link);
  }, 15000);
  return {};
}

function attachmentName(header) {
  const encoded = /;\s*filename\*\s*=\s*UTF-8'[^']*'([^;]+)/i.exec(header);
  if (encoded) {
    try { return decodeURIComponent(encoded[1].trim()); } catch { /* use plain filename */ }
  }
  const plain = /;\s*filename\s*=\s*(?:"([^"]+)"|([^;]+))/i.exec(header);
  return (plain?.[1] || plain?.[2] || "").trim();
}

async function holdAttachment(details) {
  const {url, requestId, method, statusCode, incognito, responseHeaders = []} = details;
  if (incognito || statusCode !== 200 || !validLink(url)) return {};
  const {earlySites = []} = await api.storage.local.get("earlySites");
  if (!earlySites.includes(new URL(url).hostname)) return {};
  const header = name => responseHeaders.find(h => h.name.toLowerCase() === name)?.value || "";
  const disposition = header("content-disposition");
  if (!/^attachment(?:;|$)/i.test(disposition.trim())) return {};
  if (method !== "GET" || pageSave(header("content-type"))) return releaseResponse(url, requestId);
  const id = "http-" + requestId;
  const item = {url, id, referrer: details.originUrl};
  held.set(id, item);
  let status = "returned";
  try {
    if (!await eligible(item) || !held.has(id)) return releaseResponse(url, id);
    const name = attachmentName(disposition).split(/[\\/]/).pop();
    void report("waiting");
    status = await decide(item, url, name, Number(header("content-length")));
  } catch { status = "error"; }
  finally { held.delete(id); }
  void report(status);
  return stopBrowser(status) ? {cancel: true} : releaseResponse(url, id);
}

function responseEnded({requestId}) {
  const id = "http-" + requestId;
  held.delete(id);
  pending.get(id)?.("returned");
}

// Firefox only. Host access is granted for individual HTTPS sites in the popup.
function listenForAttachments() {
  const web = api.webRequest;
  if (!web?.onHeadersReceived || web.onHeadersReceived.hasListener(holdAttachment)) return;
  const filter = {urls: ["https://*/*"], types: ["main_frame"]};
  web.onHeadersReceived.addListener(holdAttachment, filter, ["blocking", "responseHeaders"]);
  web.onErrorOccurred.addListener(responseEnded, filter);
}

if (api.downloads.onDeterminingFilename) {
  // Chromium may finish a small file between onCreated and pause(). Hold
  // filename selection while pausing; the browser must always get one reply.
  api.downloads.onDeterminingFilename.addListener((item, suggest) => {
    let replied = false;
    const release = () => {
      if (replied) return;
      replied = true;
      clearTimeout(deadline);
      suggest();
    };
    const deadline = setTimeout(release, 10000);
    capture(item).finally(release);
    return true;
  });
} else {
  api.downloads.onCreated.addListener(item => { void capture(item); });
  if (api.permissions) {
    api.permissions.onAdded.addListener(() => { void attachIfAllowed(); });
    function attachIfAllowed() {
      return api.permissions.contains({permissions: ["webRequest", "webRequestBlocking"]})
        .then(ok => { if (ok) listenForAttachments(); });
    }
    void attachIfAllowed();
  }
}
