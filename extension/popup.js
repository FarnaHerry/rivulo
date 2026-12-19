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
api.storage.local.get(["enabled", "lastStatus"]).then(({enabled = true, lastStatus}) => {
  toggle.checked = enabled;
  toggle.disabled = false;
  result(lastStatus);
});
toggle.onchange = async () => {
  try { await api.storage.local.set({enabled: toggle.checked}); }
  catch { toggle.checked = !toggle.checked; result("saveFailed"); }
};
api.storage.onChanged.addListener((changes, area) => {
  if (area === "local" && changes.lastStatus) result(changes.lastStatus.newValue);
});
document.querySelector("form").onsubmit = async event => {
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
