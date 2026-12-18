chrome.runtime.onInstalled.addListener(() => {
  chrome.contextMenus.create({
    id: "send", title: chrome.i18n.getMessage("send"), contexts: ["link"],
    targetUrlPatterns: ["http://*/*", "https://*/*"]
  });
});

chrome.contextMenus.onClicked.addListener(({menuItemId, linkUrl}) => {
  if (menuItemId !== "send" || !linkUrl) return;
  chrome.runtime.sendNativeMessage("io.github.farnaherry.rivulo", {url: linkUrl}, result => {
    const ok = !chrome.runtime.lastError && result?.queued;
    chrome.action.setBadgeText({text: ok ? "✓" : "!"});
    chrome.action.setTitle({title: chrome.i18n.getMessage(ok ? "queued" : "error")});
  });
});
