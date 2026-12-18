chrome.runtime.onInstalled.addListener(() => {
  chrome.contextMenus.create({
    id: "send", title: "发送链接到 Rivulo", contexts: ["link"],
    targetUrlPatterns: ["http://*/*", "https://*/*"]
  });
});

chrome.contextMenus.onClicked.addListener(({menuItemId, linkUrl}) => {
  if (menuItemId !== "send" || !linkUrl) return;
  chrome.runtime.sendNativeMessage("io.github.farnaherry.rivulo", {url: linkUrl}, result => {
    const ok = !chrome.runtime.lastError && result?.queued;
    chrome.action.setBadgeText({text: ok ? "✓" : "!"});
    chrome.action.setTitle({title: ok ? "请在 Rivulo 中确认下载" : "请检查 Rivulo 本地宿主注册"});
  });
});
