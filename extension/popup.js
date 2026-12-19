const api = globalThis.browser ?? chrome;
const message = key => api.i18n.getMessage(key);
const field = id => document.getElementById(id);
document.documentElement.lang = api.i18n.getUILanguage();
for (const node of document.querySelectorAll("[data-text]"))
  node.textContent = message(node.dataset.text);

function result(status) {
  field("result").textContent = status ? message(status) : "";
}

async function check() {
  field("check").disabled = true;
  const connection = field("connection");
  connection.textContent = message("checking");
  let status = "missing";
  try {
    const reply = await api.runtime.sendNativeMessage("io.github.farnaherry.rivulo", {op: "ping"});
    status = reply?.protocol === 1 ? (reply.running ? "ready" : "offline") : "legacy";
  } catch { /* Show registration instructions below. */ }
  connection.textContent = message(status);
  connection.dataset.ready = status === "ready";
  field("check").disabled = false;
}

field("check").onclick = check;
const toggle = field("enabled");
const skip = field("skip");
const once = api.storage.session ?? api.storage.local;
const firefox = !!api.runtime.getManifest().browser_specific_settings?.gecko;
let domains = [];
let bypass = false;

function drawSkip() {
  skip.disabled = !toggle.checked;
  skip.setAttribute("aria-pressed", String(bypass));
  skip.textContent = message(bypass ? "undoSkip" : "skip");
}

async function load() {
  const prefs = await api.storage.local.get(["enabled", "consent", "lastStatus", "domains"]);
  toggle.checked = !!(prefs.enabled && prefs.consent);
  toggle.disabled = false;
  result(prefs.lastStatus);
  domains = prefs.domains || [];
  bypass = !!(await once.get("skipNext")).skipNext;
  drawSkip();
  await drawSites();
}

toggle.onchange = async () => {
  try {
    await api.storage.local.set({enabled: toggle.checked, consent: toggle.checked});
    await once.remove("skipNext");
    bypass = false;
    drawSkip();
    result("");
  } catch { toggle.checked = !toggle.checked; result("saveFailed"); }
};

skip.onclick = async () => {
  try { await once.set({skipNext: !bypass}); }
  catch { result("saveFailed"); }
};
api.storage.onChanged.addListener((changes, area) => {
  if (area === "local" && changes.lastStatus) result(changes.lastStatus.newValue);
  if (changes.skipNext) {
    bypass = !!changes.skipNext.newValue;
    drawSkip();
  }
});

function domain(value) {
  const raw = value.trim();
  if (!raw || /[\\\s*@]/.test(raw)) throw Error();
  const url = new URL(raw.includes("://") ? raw : "https://" + raw);
  const host = url.hostname.toLowerCase().replace(/\.$/, "");
  if (!/^https?:$/.test(url.protocol) || !host || host.startsWith(".") || host.includes("..")) throw Error();
  return host;
}

function list(id, items, remove) {
  const container = field(id);
  container.replaceChildren();
  for (const item of items) {
    const li = document.createElement("li");
    const button = document.createElement("button");
    button.textContent = message("remove");
    button.onclick = async () => {
      try { await remove(item); await drawSites(); }
      catch { result("saveFailed"); }
    };
    li.append(item, button);
    container.append(li);
  }
}

async function saveDomains(next) {
  await api.storage.local.set({domains: next});
  domains = next;
}

async function drawSites() {
  list("domains", domains, host => saveDomains(domains.filter(d => d !== host)));
  if (!firefox) return;
  field("early").hidden = false;
  const {earlySites = []} = await api.storage.local.get("earlySites");
  list("sites", earlySites, async host => {
    await api.storage.local.set({earlySites: earlySites.filter(site => site !== host)});
    await api.permissions.remove({origins: ["https://" + host + "/*"]});
  });
}

for (const id of ["exclude", "allow"]) {
  const form = field(id);
  const input = form.querySelector("input");
  input.setAttribute("aria-label", message(id === "allow" ? "early" : "rules"));
  form.onsubmit = async event => {
    event.preventDefault();
    let host;
    try { host = domain(input.value); }
    catch { return result("invalidSite"); }
    try {
      if (id === "exclude") await saveDomains([...new Set([...domains, host])]);
      else {
        const ok = await api.permissions.request({
          permissions: ["webRequest", "webRequestBlocking"], origins: ["https://" + host + "/*"]
        });
        if (!ok) return result("denied");
        const {earlySites = []} = await api.storage.local.get("earlySites");
        await api.storage.local.set({earlySites: [...new Set([...earlySites, host])]});
      }
      input.value = "";
      result("");
      await drawSites();
    } catch { result("saveFailed"); }
  };
}
load().catch(() => result("saveFailed"));
field("manual").onsubmit = async event => {
  event.preventDefault();
  const input = field("url");
  field("send").disabled = true;
  try {
    const url = new URL(input.value);
    if (!["http:", "https:"].includes(url.protocol) || url.username || url.password)
      return result("invalid");
    const status = await api.runtime.sendMessage({op: "send", url: url.href});
    result(status);
    if (status === "queued") input.value = "";
  } catch { result("error"); }
  finally { field("send").disabled = false; }
};
check();
