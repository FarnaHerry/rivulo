// Run on Linux with a disposable Chrome for Testing profile. Simulate only
// desktop decisions, keeping the browser, download API and native host real.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const os = require("node:os");
const http = require("node:http");
const {execFileSync, spawn} = require("node:child_process");
const {setTimeout: delay} = require("node:timers/promises");
const {chromium} = require("playwright-core");

const id = "dllnolbmaaleimcjeamjhaepbbbbiemd";
const extension = path.resolve("extension");
const home = fs.mkdtempSync(path.join(os.tmpdir(), "rivulo-browser-"));
const profile = path.join(home, ".config/google-chrome-for-testing");
const state = path.join(home, "state");
const env = {...process.env, HOME: home, XDG_CONFIG_HOME: path.join(home, ".config"),
             RIVULO_STATE_DIR: state, NO_PROXY: "127.0.0.1"};
let directRequests = 0;
const server = http.createServer((req, res) => {
  if (req.url === "/") return res.end('<a href="/direct.zip">Direct</a><a href="/marked" download="named.zip">Marked</a>' +
    '<a href="/playlist.m3u8?example=private">Media</a><a href="/playlist.m3u8?example=private#copy">Duplicate</a>' +
    '<a href="blob:https://example.test/file.mp4">Blob</a><a href="/image.webp">Image</a>' +
    '<a href="ftp://example.test/file.mp4">FTP</a><a href="sftp://example.test/file.mp4">SFTP</a>' +
    '<a href="/oversize.mp4?' + "a".repeat(16384) + '">Oversize</a>' +
    '<a href="/sample.txt">Download</a><a href="/fast.txt">Tiny</a>');
  if (req.url.startsWith("/playlist") || req.url === "/image.webp") {
    ++directRequests;
    return res.end();
  }
  if (req.url === "/direct.zip" || req.url === "/marked") {
    ++directRequests;
    res.writeHead(200, {"Content-Type":"application/octet-stream", "Content-Disposition":"attachment"});
    return res.end("test");
  }
  if (req.url === "/fast.txt") {
    res.writeHead(200, {"Content-Type": "text/plain", "Content-Disposition": 'attachment; filename="tiny.txt"'});
    return res.end("tiny");
  }
  res.writeHead(200, {"Content-Type": "text/plain", "Content-Length": 1024 * 1024,
                      "Content-Disposition": 'attachment; filename="server-name.txt"'});
  let remaining = 64;
  const interval = setInterval(() => {
    res.write(Buffer.alloc(16384, 65));
    if (!--remaining) res.end();
  }, 70);
  res.on("close", () => clearInterval(interval));
});

async function waitFor(fn) {
  for (let n = 0; n < 100; ++n) {
    const value = await fn();
    if (value) return value;
    await delay(120);
  }
  throw Error("Timed out waiting for " + fn);
}

async function main() {
  assert.equal(process.platform, "linux");
  fs.mkdirSync(state);
  const manifest = execFileSync("python", ["scripts/register_host.py", process.argv[2], id],
    {env, encoding: "utf8"}).trim();
  assert.equal(path.dirname(manifest), path.join(home, ".config/google-chrome/NativeMessagingHosts"));
  // Chrome for Testing uses a separate user data directory from Chrome stable.
  fs.cpSync(path.dirname(manifest), path.join(profile, "NativeMessagingHosts"), {recursive:true});
  const desktop = spawn("flock", [path.join(state, "desktop.lock"), "cat"], {env});
  server.listen(0, "127.0.0.1");
  let context;
  try {
    context = await chromium.launchPersistentContext(profile, {
      env, headless: false, args: ["--disable-extensions-except=" + extension, "--load-extension=" + extension]
    });
    const worker = context.serviceWorkers()[0] || await context.waitForEvent("serviceworker", {timeout:15000});
    assert.equal(worker.url(), "chrome-extension://" + id + "/background.js");
    const panel = await context.newPage();
    await panel.goto("chrome-extension://" + id + "/popup.html");
    await panel.locator("#connection[data-ready]").waitFor();
    console.log("Status:", await panel.locator("#connection").textContent());
    assert.equal(await panel.locator("#connection").getAttribute("data-ready"), "true");
    await panel.locator("#enabled:enabled").waitFor();
    const form = panel.locator("#manual");
    await panel.locator("#url").fill("ftp://example.test/file.zip");
    const before = await form.boundingBox();
    await panel.locator("#send").click();
    await panel.locator("#result").waitFor();
    assert.deepEqual(await form.boundingBox(), before);
    await panel.locator("#result").waitFor({state:"hidden", timeout:6000});
    assert.deepEqual(await form.boundingBox(), before);
    assert.equal(await panel.locator("#enabled").isChecked(), false);
    await panel.locator("#enabled").check();
    await waitFor(() => worker.evaluate(async () => (await chrome.storage.local.get("consent")).consent));
    const page = await context.newPage();
    // Exercise normal Chrome filename selection, not Playwright's GUID downloads.
    const session = await context.newCDPSession(page);
    await session.send("Browser.setDownloadBehavior", {behavior: "default"});
    const base = "http://127.0.0.1:" + server.address().port;
    await page.goto(base);
    const downloads = () => worker.evaluate(() => chrome.downloads.search({orderBy:["-startTime"]}));
    const latest = async () => (await downloads())[0];
    const dir = path.join(state, "inbox");
    const getOffer = async () => path.join(dir, await waitFor(() => fs.existsSync(dir) &&
      fs.readdirSync(dir).find(f => f.endsWith(".capture"))));
    async function choose(offer, status, check) {
      if (status === "cancelled") return fs.unlinkSync(offer);
      if (status === "returned") return fs.renameSync(offer, offer.replace(/\.capture$/, ".browser"));
      const taking = offer.replace(/\.capture$/, ".taking");
      fs.renameSync(offer, offer.replace(/\.capture$/, ".checking"));
      await waitFor(() => fs.existsSync(taking));
      await check();
      fs.renameSync(taking, offer.replace(/\.capture$/, ".accepted"));
    }
    const waitStatus = status => waitFor(() => worker.evaluate(async s =>
      (await chrome.storage.local.get("lastStatus")).lastStatus === s, status));
    // Keep the web page active as it would be with a toolbar popup.
    await page.bringToFront();
    await panel.evaluate(() => document.querySelector("#scan").click());
    await panel.locator("#items button").first().waitFor({timeout:5000});
    assert.equal(await panel.locator("#filters button").count(), 3);
    assert.equal(await panel.locator("#items li").count(), 1);
    assert.equal(await panel.locator("#items span").textContent(), "playlist.m3u8");
    assert.ok(!(await panel.locator("#items").textContent()).includes("private"));
    assert.equal(directRequests, 0);
    await panel.evaluate(() => document.querySelector("#items button").click());
    const resource = await getOffer();
    assert.equal(fs.readFileSync(resource, "utf8").split("\n")[0], base + "/playlist.m3u8?example=private");
    await choose(resource, "cancelled");
    await waitStatus("cancelled");
    assert.equal(directRequests, 0);
    assert.deepEqual(await downloads(), []);
    console.log("Page scan, selection and cancellation passed");
    for (const [url, status] of [["/direct.zip","accepted"], ["/marked","cancelled"], ["/marked","returned"]]) {
      await page.locator('a[href="' + url + '"]').click();
      const offer = await getOffer();
      const [link, leaf] = fs.readFileSync(offer, "utf8").split("\n");
      assert.equal(link, base + url);
      if (url === "/marked") assert.equal(leaf, "named.zip");
      assert.equal(directRequests, 0);
      assert.deepEqual(await downloads(), []);
      await choose(offer, status, async () => assert.deepEqual(await downloads(), []));
      await waitStatus(status);
      if (status === "returned") {
        await waitFor(async () => (await latest())?.state === "complete");
        assert.equal(directRequests, 1);
        assert.equal((await downloads()).length, 1);
      } else {
        assert.equal(directRequests, 0);
        assert.deepEqual(await downloads(), []);
      }
      console.log("Direct link", status);
    }
    let original;
    for (const [url, name, status] of [
      ["/sample.txt", "server-name.txt", "returned"],
      ["/sample.txt", "server-name.txt", "cancelled"],
      ["/sample.txt", "server-name.txt", "accepted"],
      ["/fast.txt", "tiny.txt", "accepted"]
    ]) {
      await page.locator('a[href="' + url + '"]').click();
      await waitFor(async () => (await latest())?.paused);
      const paused = await latest();
      const offer = await getOffer();
      const [link, leaf, size] = fs.readFileSync(offer, "utf8").split("\n");
      assert.equal(link, base + url);
      assert.equal(leaf, name);
      if (size) assert.equal(Number(size), url === "/fast.txt" ? 4 : 1024 * 1024);
      // Exercise Chrome's filename deadline while the desktop dialog stays open.
      if (status === "accepted" && url === "/sample.txt") await delay(11000);
      await choose(offer, status, async () => assert.equal((await latest()).paused, true));
      await waitStatus(status);
      if (status === "returned") {
        await waitFor(async () => (await latest()).state === "complete");
        original = (await latest()).filename;
        assert.equal(fs.statSync(original).size, 1024 * 1024);
      } else {
        await waitFor(async () => !(await downloads()).some(d => d.id === paused.id));
        assert.equal((await downloads()).length, 2);
        assert.equal((await latest()).filename, original);
        const copies = () => fs.readdirSync(path.dirname(original)).filter(f =>
          /^(server-name|tiny).*\.txt(\.crdownload)?$/.test(f));
        await waitFor(() => copies().length === 1);
        assert.deepEqual(copies(), [path.basename(original)]);
      }
      console.log("Fallback history verified", status);
    }
    async function browserOnly() {
      const count = (await downloads()).length;
      await page.locator("a").last().click();
      await waitFor(async () => (await downloads()).length > count && (await latest()).state === "complete");
      assert.equal(fs.readdirSync(path.join(state,"inbox")).some(f => f.endsWith(".capture")), false);
    }
    await panel.locator("#skip").click();
    await panel.locator('#skip[aria-pressed="true"]').waitFor();
    await browserOnly();
    await panel.locator('#skip[aria-pressed="false"]').waitFor();
    await panel.locator("summary").click();
    await panel.locator("#exclude input").fill(base);
    await panel.locator("#exclude button").click();
    await panel.locator("#domains button").waitFor();
    await browserOnly();
    if (fs.existsSync("target/store")) {
      // A real extension page in a disposable profile, with only local test data.
      await panel.locator("body").screenshot({path:"target/store/chrome-panel.png"});
    }
    await panel.locator("#domains button").click();
    await panel.locator("#domains button").waitFor({state: "hidden"});
    await panel.locator("#enabled").uncheck();
    await waitFor(() => worker.evaluate(async () => (await chrome.storage.local.get("enabled")).enabled === false));
    await browserOnly();
    assert.equal((await downloads()).length, 5);
    await panel.locator("#url").fill(base + "/manual");
    await panel.locator("#send").click();
    await waitFor(() => fs.readdirSync(path.join(state,"inbox")).some(f => f.endsWith(".url")));
    console.log("Opt out and manual submission passed");
  } catch (error) {
    if (context?.serviceWorkers()[0]) {
      console.log(await context.serviceWorkers()[0].evaluate(async () =>
        [await chrome.storage.local.get(null), await chrome.downloads.search({})]).catch(() => "Worker stopped"));
    }
    throw error;
  } finally {
    desktop.stdin.end();
    server.close();
    await context?.close();
    fs.rmSync(home, {recursive: true, force: true});
  }
}
main().catch(err => { console.error(err); process.exitCode = 1; });
