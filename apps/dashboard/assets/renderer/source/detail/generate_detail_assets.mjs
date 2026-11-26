import crypto from "node:crypto";
import fs from "node:fs";
import { createRequire } from "node:module";
import path from "node:path";
import { fileURLToPath } from "node:url";

const require = createRequire(import.meta.url);
const sharp = require("sharp");

const sourceRoot = path.dirname(fileURLToPath(import.meta.url));
const manifest = JSON.parse(fs.readFileSync(path.join(sourceRoot, "manifest.json")));
const outputPath = path.resolve(sourceRoot, manifest.generator.output);

function sha256(data) {
  return crypto.createHash("sha256").update(data).digest("hex");
}

function byteRows(buffer) {
  const rows = [];
  for (let offset = 0; offset < buffer.length; offset += 16) {
    const row = [...buffer.subarray(offset, offset + 16)]
      .map((value) => `0x${value.toString(16).padStart(2, "0")}`)
      .join(", ");
    rows.push(`    ${row},`);
  }
  return rows.join("\n");
}

async function render(asset) {
  const rendered = [];
  for (const source of asset.sources) {
    const sourcePath = path.join(sourceRoot, source.path);
    const bytes = fs.readFileSync(sourcePath);
    if (sha256(bytes) !== source.sha256) {
      throw new Error(`source hash mismatch: ${source.path}`);
    }
    rendered.push(await sharp(bytes)
      .resize(asset.width, asset.height, { fit: manifest.generator.resize_fit })
      .ensureAlpha()
      .raw()
      .toBuffer());
  }
  const digest = sha256(rendered[0]);
  if (digest !== asset.rendered_rgba_sha256) {
    throw new Error(`render hash mismatch: ${asset.semantic_id}`);
  }
  for (const candidate of rendered.slice(1)) {
    if (!candidate.equals(rendered[0])) {
      throw new Error(`semantic sources diverged: ${asset.semantic_id}`);
    }
  }
  return rendered[0];
}

function rgbaToLvglArgb8888(rgba) {
  const bgra = Buffer.allocUnsafe(rgba.length);
  for (let offset = 0; offset < rgba.length; offset += 4) {
    bgra[offset] = rgba[offset + 2];
    bgra[offset + 1] = rgba[offset + 1];
    bgra[offset + 2] = rgba[offset];
    bgra[offset + 3] = rgba[offset + 3];
  }
  return bgra;
}

const sections = [
  "/* Generated from archived Figma SVG assets. Do not edit by hand. */",
  "#include \"lvgl.h\"",
  "",
  "#ifndef LV_ATTRIBUTE_MEM_ALIGN",
  "#define LV_ATTRIBUTE_MEM_ALIGN",
  "#endif",
  "",
];

for (const asset of manifest.assets) {
  const buffer = rgbaToLvglArgb8888(await render(asset));
  const macro = `LV_ATTRIBUTE_${asset.symbol.toUpperCase()}`;
  sections.push(
    `#ifndef ${macro}`,
    `#define ${macro}`,
    "#endif",
    "",
    "static const",
    `LV_ATTRIBUTE_MEM_ALIGN LV_ATTRIBUTE_LARGE_CONST ${macro}`,
    `uint8_t ${asset.symbol}_map[] = {`,
    byteRows(buffer),
    "};",
    `const lv_image_dsc_t ${asset.symbol} = {`,
    "    .header = {",
    "        .magic = LV_IMAGE_HEADER_MAGIC,",
    "        .cf = LV_COLOR_FORMAT_ARGB8888,",
    `        .w = ${asset.width},`,
    `        .h = ${asset.height},`,
    `        .stride = ${asset.width * 4},`,
    "    },",
    `    .data_size = sizeof(${asset.symbol}_map),`,
    `    .data = ${asset.symbol}_map,`,
    "};",
    "",
  );
}

const output = sections.join("\n");
if (!fs.existsSync(outputPath) || fs.readFileSync(outputPath, "utf8") !== output) {
  fs.writeFileSync(outputPath, output);
}
