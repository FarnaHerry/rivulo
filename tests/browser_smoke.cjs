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
const server = http.createServer((req, res) => {
  if (req.url === "/") return res.end('<a href="/sample.txt">Download</a><a href="/fast.txt">Tiny</a>');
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
    let original;
    for (const [url, name, accepted] of [
      ["/sample.txt", "server-name.txt", false],
      ["/sample.txt", "server-name.txt", true],
      ["/fast.txt", "tiny.txt", true]
    ]) {
      await page.locator(`a[href="${url}"]`).click();
      await waitFor(async () => (await latest())?.paused);
      const dir = path.join(state, "inbox");
      const file = await waitFor(() => fs.existsSync(dir) && fs.readdirSync(dir).find(f => f.endsWith(".capture")));
      const offer = path.join(dir, file);
      const [link, leaf, size] = fs.readFileSync(offer, "utf8").split("\n");
      assert.equal(link, base + url);
      assert.equal(leaf, name);
      if (size) assert.equal(Number(size), url === "/fast.txt" ? 4 : 1024 * 1024);
      if (accepted) {
        // Let Chrome finish filename selection during a longer desktop review.
        if (url === "/sample.txt") await delay(11000);
        const taking = offer.replace(/\.capture$/, ".taking");
        fs.renameSync(offer, offer.replace(/\.capture$/, ".checking"));
        await waitFor(() => fs.existsSync(taking));
        assert.equal((await latest()).paused, true);
        fs.renameSync(taking, offer.replace(/\.capture$/, ".accepted"));
      } else fs.unlinkSync(offer);
      await waitFor(async () => (await latest()).state === (accepted ? "interrupted" : "complete"));
      if (!accepted) {
        original = (await latest()).filename;
        assert.equal(fs.statSync(original).size, 1024 * 1024);
      } else {
        const copies = () => fs.readdirSync(path.dirname(original)).filter(f =>
          /^(server-name|tiny).*\.txt(\.crdownload)?$/.test(f));
        await waitFor(() => copies().length === 1);
        assert.deepEqual(copies(), [path.basename(original)]);
      }
      console.log(accepted ? "Desktop accepted, browser cancelled" : "Desktop declined, browser completed");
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
    assert.equal((await downloads()).length, 6);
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
