// Optional asset build. Install sharp@0.34.5 under target/brand to regenerate.
const sharp = require("../target/brand/node_modules/sharp");
const fs = require("node:fs/promises");
const path = require("node:path");

async function compile() {
  const root = path.join(__dirname, "..");
  const logo = sharp(path.join(root, "assets/rivulo.png"));
  const sizes = [16, 24, 32, 48, 64, 128, 256];
  const header = Buffer.alloc(6 + sizes.length * 16);
  header.writeUInt16LE(1, 2);
  header.writeUInt16LE(sizes.length, 4);
  const parts = [header];
  let offset = header.length;
  for (const [i, size] of sizes.entries()) {
    const png = await logo.clone().resize(size, size).png().toBuffer();
    if (size === 64) await fs.writeFile(path.join(root, "resources/images/rivulo.png"), png);
    if ([16, 32, 48, 128].includes(size))
      await fs.writeFile(path.join(root, "extension", `icon${size}.png`), png);
    // The ICO directory stores 256 as zero in its one-byte dimensions.
    const entry = 6 + i * 16;
    header[entry] = header[entry + 1] = size % 256;
    header.writeUInt16LE(1, entry + 4);
    header.writeUInt16LE(32, entry + 6);
    header.writeUInt32LE(png.length, entry + 8);
    header.writeUInt32LE(offset, entry + 12);
    parts.push(png);
    offset += png.length;
  }
  await fs.writeFile(path.join(root, "assets/rivulo.ico"), Buffer.concat(parts));
}

compile();
