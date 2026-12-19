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

  // Scan only on demand. No network probes, observers or persistent URL list.
  function resources() {
    const found = new Map();
    const types = {
      media: /\.(?:m3u8|mpd|mp4|m4v|mkv|webm|mov|avi|flv|mp3|wav|ogg|opus|flac|aac|m4a)$/i,
      files: /\.(?:zip|7z|rar|gz|bz2|xz|tar|tgz|zst|iso|exe|msi|msix|dmg|pkg|apk|deb|rpm|appimage|pdf|epub|docx?|xlsx?|pptx?|csv|txt|torrent)$/i,
      images: /\.(?:png|jpe?g|webp|gif|avif|svg|bmp|ico)$/i
    };
    function add(raw, hint) {
      if (!raw || raw.length > 16384 || raw.startsWith("#")) return;
      let url;
      try { url = new URL(raw, document.baseURI); } catch { return; }
      if (!/^https?:$/.test(url.protocol) || url.username || url.password) return;
      url.hash = "";
      if (found.has(url.href) || url.href.length > 16384) return;
      const type = Object.keys(types).find(key => types[key].test(url.pathname)) || hint;
      if (!type) return;
      found.set(url.href, {url: url.href, type});
    }
    for (const node of document.querySelectorAll("video,audio,video source,audio source"))
      add(node.currentSrc || node.getAttribute("src"), "media");
    for (const entry of performance.getEntriesByType("resource"))
      add(entry.name, ["video", "audio"].includes(entry.initiatorType) ? "media" : undefined);
    for (const node of document.querySelectorAll("a[href]"))
      add(node.getAttribute("href"), node.hasAttribute("download") ? "files" : undefined);
    for (const node of document.images) add(node.currentSrc || node.getAttribute("src"), "images");
    // Keep large galleries from crowding out video manifests and documents.
    const items = [];
    for (const type of Object.keys(types))
      items.push(...Array.from(found.values()).filter(item => item.type === type).slice(0, 60));
    return {items, truncated: items.length < found.size};
  }

  api.runtime.onMessage.addListener((request, sender, respond) => {
    if (request?.op !== "scan" || sender.id !== api.runtime.id ||
        sender.url !== api.runtime.getURL("popup.html")) return;
    respond(resources());
  });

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
