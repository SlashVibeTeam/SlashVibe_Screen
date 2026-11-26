import crypto from "node:crypto";
import fs from "node:fs";
import { createRequire } from "node:module";
import path from "node:path";
import { fileURLToPath } from "node:url";

const require = createRequire(import.meta.url);
const sharp = require("sharp");

const sourceRoot = path.dirname(fileURLToPath(import.meta.url));
const manifest = JSON.parse(
  fs.readFileSync(path.join(sourceRoot, "manifest.json")),
);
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
  const sourcePath = path.join(sourceRoot, asset.source);
  const source = fs.readFileSync(sourcePath);
  if (sha256(source) !== asset.source_sha256) {
    throw new Error(`source hash mismatch: ${asset.source}`);
  }
  const composited = await sharp(source)
    .extract(asset.crop)
    .removeAlpha()
    .resize(asset.width, asset.height, { fit: manifest.generator.resize_fit })
    .raw()
    .toBuffer();
  const rendered = Buffer.alloc(asset.width * asset.height * 4);
  for (let sourceOffset = 0, targetOffset = 0;
       sourceOffset < composited.length;
       sourceOffset += 3, targetOffset += 4) {
    const red = composited[sourceOffset];
    const green = composited[sourceOffset + 1];
    const blue = composited[sourceOffset + 2];
    const alpha = Math.max(red, green, blue);
    rendered[targetOffset] = alpha === 0 ? 0 : Math.round(red * 255 / alpha);
    rendered[targetOffset + 1] = alpha === 0 ? 0 : Math.round(green * 255 / alpha);
    rendered[targetOffset + 2] = alpha === 0 ? 0 : Math.round(blue * 255 / alpha);
    rendered[targetOffset + 3] = alpha;
  }
  if (sha256(rendered) !== asset.rendered_rgba_sha256) {
    throw new Error(
      `render hash mismatch: ${asset.semantic_id} actual=${sha256(rendered)}`,
    );
  }
  return rendered;
}

const sections = [
  "/* Generated from the user-approved boot reference PNGs. Do not edit by hand. */",
  "#include \"lvgl.h\"",
  "",
  "#ifndef LV_ATTRIBUTE_MEM_ALIGN",
  "#define LV_ATTRIBUTE_MEM_ALIGN",
  "#endif",
  "",
];

for (const asset of manifest.assets) {
  const buffer = await render(asset);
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
