// Observe only ordinary top-level link activations. Let the site handle
// scripted controls, modified clicks, and anything already prevented.
(() => {
  const api = globalThis.browser ?? chrome;
  if (api.extension.inIncognitoContext) return;
  let enabled = false, domains = [];
  async function refresh() {
    const prefs = await api.storage.local.get(["enabled", "consent", "domains"]);
    domains = prefs.domains || [];
    enabled = prefs.enabled && prefs.consent;
  }
  api.storage.onChanged.addListener((changes, area) => {
    if (area === "local" && (changes.enabled || changes.consent || changes.domains)) void refresh();
  });
  void refresh();

  function excluded(host) {
    host = host.replace(/\.$/, "");
    return domains.some(d => host === d || host.endsWith("." + d));
  }

  window.addEventListener("click", event => {
    if (!enabled || !event.isTrusted || !event.cancelable || event.defaultPrevented ||
        event.button !== 0 || event.ctrlKey || event.shiftKey || event.altKey || event.metaKey) return;
    const a = event.composedPath().find(node => node instanceof HTMLAnchorElement);
    if (!a || !a.getAttribute("href") || a.hasAttribute("onclick") || a.hasAttribute("ping") ||
        !/^https?:$/.test(a.protocol) || a.username || a.password ||
        excluded(location.hostname) || excluded(a.hostname)) return;
    if (a.hash && a.href.split("#")[0] === location.href.split("#")[0]) return;
    const file = /\.(?:zip|7z|rar|gz|bz2|xz|tar|tgz|zst|iso|exe|msi|msix|dmg|pkg|apk|deb|rpm|appimage)$/i;
    if (!a.hasAttribute("download") && !file.test(a.pathname)) return;
    // Cross-origin download attributes cannot be trusted to name the file.
    const name = a.origin === location.origin ? a.download : "";
    try {
      const sent = api.runtime.sendMessage({op: "linkClick", url: a.href, name});
      event.preventDefault();
      // A lost reply can also mean the user closed an already shown dialog.
      sent.catch(() => {});
    } catch { /* Extension reloaded. Leave the native click intact. */ }
  });
})();
