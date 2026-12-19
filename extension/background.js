const api = globalThis.browser ?? chrome;
const host = "io.github.farnaherry.rivulo";
const message = key => api.i18n.getMessage(key);
const pending = new Map();

function validLink(link) {
  try {
    const url = new URL(link);
    return ["http:", "https:"].includes(url.protocol) && !url.username && !url.password;
  } catch {
    return false;
  }
}

async function report(status) {
  const error = ["error", "legacy", "resumeFailed", "cancelFailed"].includes(status);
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
  let status = "error";
  try {
    if (validLink(url) && (await api.runtime.sendNativeMessage(host, {url}))?.queued)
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

api.contextMenus.onClicked.addListener(({menuItemId, linkUrl}) => {
  if (menuItemId === "send" && linkUrl) void send(linkUrl);
});

api.runtime.onMessage.addListener((request, sender, respond) => {
  if (sender.id !== api.runtime.id || request?.op !== "send") return;
  send(request.url).then(respond);
  return true;
});

// Keep the MV3 worker alive while the desktop asks for confirmation. Only
// "accepted" authorizes cancellation. Older hosts cannot queue the link field.
function review(item, link, name) {
  return new Promise(resolve => {
    const port = api.runtime.connectNative(host);
    const timer = setTimeout(() => finish("error"), 160000);
    function finish(status) {
      if (pending.get(item.id) !== finish) return;
      pending.delete(item.id);
      clearTimeout(timer);
      port.disconnect();
      resolve(status);
    }
    pending.set(item.id, finish);
    port.onDisconnect.addListener(() => {
      void api.runtime.lastError;
      finish("error");
    });
    port.onMessage.addListener(async reply => {
      if (reply?.status === "verify") {
        try {
          const active = await current(item.id);
          const holding = !!active && active.danger === "safe" && (active.finalUrl || active.url) === link;
          port.postMessage({holding});
        } catch { finish("error"); }
        return;
      }
      if (["accepted", "returned", "offline"].includes(reply?.status)) finish(reply.status);
      else finish(reply?.queued === false ? "legacy" : "error");
    });
    try { port.postMessage({op: "capture", link, name, verify: true}); }
    catch { finish("error"); }
  });
}

// If a user acts on the browser's download, relinquish it immediately.
api.downloads.onChanged.addListener(delta => {
  if (delta.paused?.current === false || (delta.state && delta.state.current !== "in_progress"))
    pending.get(delta.id)?.("returned");
});

async function current(id) {
  const [item] = await api.downloads.search({id});
  return item?.state === "in_progress" && item.paused ? item : null;
}

async function capture(item) {
  const link = item.finalUrl || item.url;
  if (item.state !== "in_progress" || item.paused || item.incognito || item.byExtensionId ||
      item.danger !== "safe" || !validLink(item.url) || !validLink(link)) return;
  const {id} = item;
  let paused = false;
  let status = "error";
  try {
    const {enabled = true} = await api.storage.local.get("enabled");
    if (!enabled) return;
    await api.downloads.pause(id);
    paused = true;
    const active = await current(id);
    if (!active) return;
    if (active.danger === "safe") {
      void report("waiting");
      // The native host only receives a leaf name, never the browser's download directory.
      const name = (item.filename || active.filename || "").split(/[\\/]/).pop();
      status = await review(item, link, name);
    } else status = "returned";
  } catch {
    // A small download may already have finished, or the host may be missing.
    if (!paused) return;
  }
  try {
    if (await current(id)) {
      if (status === "accepted") await api.downloads.cancel(id);
      else await api.downloads.resume(id);
    }
  } catch {
    status = status === "accepted" ? "cancelFailed" : "resumeFailed";
  }
  await report(status);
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
}
