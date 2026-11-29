#!/usr/bin/env node
// Turns a NAM capture (.nam) or a cabinet IR (.wav) into an effect file (.ZDL) for the pedal,
// with the community toolkit's own loaders (no uploaded code is executed).
//
//   node convert.cjs nam <capture.nam> <slot> <name> <toolkitDir> <out.ZDL> [eco]
//   node convert.cjs cab <ir.wav>      <slot> <name> <toolkitDir> <out.ZDL>
//
// Prints one line of JSON: {"ok":true, fileName, displayName, slot, fxid, bytes, ...} or
// {"ok":false, "error": "..."}.
'use strict';
const fs = require('fs');
const path = require('path');

async function main() {
  const [kind, input, slotText, name, toolkit, out, variant] = process.argv.slice(2);
  const tools = path.join(toolkit, 'tools');
  const SlotIdentity = require(path.join(tools, 'slot_identity.js'));
  const slot = Number(slotText);
  const buf = b => b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength);

  if (kind === 'nam') {
    const NAMLoader = require(path.join(tools, 'nam_loader.js'));
    const dir = path.join(tools, variant === 'eco' ? 'nam_template_eco' : 'nam_template');
    const manifest = JSON.parse(fs.readFileSync(path.join(dir, 'multi.json'), 'utf8'));
    const model = JSON.parse(fs.readFileSync(input, 'utf8'));
    NAMLoader.selectModel(model);
    const meta = SlotIdentity.slotMeta(manifest, slot);
    const template = fs.readFileSync(path.join(dir, meta.file));
    const r = await NAMLoader.convertNamed(model, buf(template), manifest, slot, name, null, {});
    fs.writeFileSync(out, Buffer.from(r.bytes));
    return { ok: true, fileName: r.report.filename, displayName: r.report.displayName, slot, fxid: r.report.fxid,
             bytes: r.bytes.length, capture: r.report.capture, cost: manifest.dsp_cost };
  }
  if (kind === 'cab') {
    const CabLoader = require(path.join(tools, 'cab_loader.js'));
    const dir = path.join(tools, 'cab_template');
    const manifest = JSON.parse(fs.readFileSync(path.join(dir, 'cab.json'), 'utf8'));
    const wav = CabLoader.parseWav(buf(fs.readFileSync(input)));
    const fitted = CabLoader.fit(CabLoader.prepare(wav));
    const meta = SlotIdentity.slotMeta(manifest, slot);
    const template = fs.readFileSync(path.join(dir, meta.file));
    const r = await CabLoader.fillCab(buf(template), manifest, slot, fitted, name, null);
    fs.writeFileSync(out, Buffer.from(r.bytes));
    return { ok: true, fileName: r.report.filename, displayName: r.report.displayName, slot, fxid: r.report.fxid,
             bytes: r.bytes.length, fitRmsDb: fitted.errorDb, fitWorstDb: fitted.worstDb };
  }
  throw new Error('Unknown kind ' + kind);
}

main().then(r => console.log(JSON.stringify(r)),
            e => { console.log(JSON.stringify({ ok: false, error: e.message })); process.exitCode = 1; });
