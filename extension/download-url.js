// Match the native inbox limit after URL serialization. International host
// names and percent-encoded paths can take more bytes than the input text.
function rivuloDownloadUrl(raw, base) {
  if (typeof raw !== "string" || !raw || raw.length > 16384 ||
      (!base && !/^https?:\/\/[^/\\?#\s]/i.test(raw))) return null;
  try {
    const url = new URL(raw, base);
    if (!["http:", "https:"].includes(url.protocol) || url.username || url.password ||
        url.href.length > 16384) return null;
    return url;
  } catch {
    return null;
  }
}

// Use the same test before preventing a click and before processing its
// message. The browser provides an already serialized absolute URL here.
function validLink(link) {
  return typeof link === "string" && rivuloDownloadUrl(link)?.href === link;
}
