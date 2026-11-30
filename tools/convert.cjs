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

// A plain-words reason when the capture is a full-size NAM model, which the pedal cannot run.
function tooHeavy(model) {
  if (!model || typeof model !== 'object') return 'This file is not a NAM capture.';
  if (model.architecture === 'SlimmableContainer') return null; // may hold an A2 Lite model; the loader checks
  if (model.architecture !== 'WaveNet')
    return 'This capture uses the ' + model.architecture + ' architecture. The pedal can only run "A2 Lite" NAM captures (a small WaveNet).';
  const layers = (model.config && model.config.layers) || [];
  const channels = layers.map(l => l.channels).join(' + ');
  if (layers.length !== 1 || layers[0].channels !== 3)
    return 'This is a full-size NAM capture (WaveNet, ' + channels + ' channels), too heavy for the pedal: it can only run '
         + '"A2 Lite" captures (3 channels, about 1,900 weights instead of ' + ((model.weights || []).length || 'many') + '). '
         + 'Look for the A2 Lite version of this capture.';
  return null;
}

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
    let model;
    try { model = JSON.parse(fs.readFileSync(input, 'utf8')); }
    catch (e) { throw new Error('This file is not a NAM capture (it is not valid JSON).'); }
    // Captures from before NAM 0.5.2 have no sample_rate: NAM trained them all at 48 kHz.
    if (model && typeof model === 'object' && model.sample_rate === undefined)
      model.sample_rate = 48000;
    const why = tooHeavy(model);
    if (why) throw new Error(why);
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
