// The README / ficsit.app banner, lineups (every tier, then each group of machines) and the 512px logo (docs/media), in the sister mods' style, from render-looks.py's
// transparent renders: blender -b --factory-startup --python scripts/render-looks.py -- <dir> --clear <machine> <tier>,
// trimmed into docs/media/render-<machine><tier>.png. Run: node scripts/make-banner.mjs   (Playwright's Chromium)
import {readFile} from 'node:fs/promises';
const env = process.env;
const {chromium} = await import(env.PLAYWRIGHT ?? '/home/dev/.claude/skills/playwright-skill/node_modules/playwright/index.mjs');
const FONT = env.FONT ?? new URL('../../teleportlogistics/assets/vendor/OpenSans/OpenSans-Bold.ttf', import.meta.url).pathname;
const media = new URL('../docs/media/', import.meta.url).pathname;
const b64 = async p => (await readFile(p)).toString('base64');
const img = async n => `data:image/png;base64,${await b64(media + `render-${n}.png`)}`;
const [CON, REF, MIN, SME, NUC] = await Promise.all(['HyperconstructorMk5', 'HyperrefineryMk4', 'HyperminerMk6', 'HypersmelterMk6', 'HyperNuclearPowerPlantMk6'].map(img));
// Tier light colours, Mk.1 to Flux (blender-parts TIER_COLOURS)
const colours = ['#28d7ff', '#ffaa1e', '#ff32c8', '#46ff5a', '#ff3c2d', '#965aff', '#ebf0ff'], rainbow = colours.join(',');
const TIER = ['Mk1', 'Mk2', 'Mk3', 'Mk4', 'Mk5', 'Mk6', 'Flux'], TIER_NAME = ['Mk.1', 'Mk.2', 'Mk.3', 'Mk.4', 'Mk.5', 'Mk.6', 'Flux'];
// Listing graphics: [machine, tier index, name, what it does], one card each, the tier's colour under the name.
const card = async ([m, t, name, what], w, h) => `<div style="width:${w}px;text-align:center;white-space:nowrap">
  <div style="height:${h}px;display:flex;align-items:flex-end;justify-content:center"><img src="${await img(m + TIER[t])}" style="max-width:${w - 16}px;max-height:${h}px"></div>
  <div style="font:700 16px Plate;color:#ebf0ff;margin-top:10px">${name} <span style="color:${colours[t]}">${TIER_NAME[t]}</span></div>
  <div style="font:700 12px Plate;color:#9fb3c3;margin-top:3px">${what}</div></div>`;
const lineup = async (cards, w, h) => `<div style="height:100%;display:flex;flex-wrap:wrap;align-items:flex-end;align-content:space-evenly;justify-content:center;gap:0 14px;padding:10px 10px 14px">
  ${(await Promise.all(cards.map(c => card(c, w, h)))).join('')}</div>`;
const RATES = ['2,400', '10,000', '30,000', '60,000', '90,000', '120,000', 'up to 240,000'];
const TIERS = await lineup(RATES.map((r, t) => ['Hyperconstructor', t, '', `${r} a minute`]), 195, 140);
const PRODUCTION = await lineup([['Hypersmelter', 0, 'Hypersmelter', '2,400 ingots a minute'], ['Hyperconstructor', 1, 'Hyperconstructor', '10,000 a minute through its busiest belt'],
  ['Hyperassembler', 2, 'Hyperassembler', '30,000 a minute through its busiest belt'], ['Hyperfoundry', 3, 'Hyperfoundry', '60,000 a minute through its busiest belt'],
  ['Hypermanufacturer', 5, 'Hypermanufacturer', '120,000 a minute through its busiest belt']], 270, 170);
const FLUIDS = await lineup([['Hyperrefinery', 0, 'Hyperrefinery', '2,400 a minute, or 1,200 m³ on a pipe'], ['Hyperpackager', 1, 'Hyperpackager', '10,000 a minute, or 2,400 m³'],
  ['Hyperblender', 2, 'Hyperblender', '30,000 a minute, or 6,000 m³'], ['Hyperconverter', 3, 'Hyperconverter', '60,000 a minute, or 15,000 m³'],
  ['HyperParticleAccelerator', 4, 'Hyper Particle Accelerator', '90,000 a minute, or 30,000 m³'], ['HyperQuantumEncoder', 6, 'Hyper Quantum Encoder', 'up to 240,000, or 60,000 m³']], 270, 170);
const EXTRACTORS = await lineup([['Hyperminer', 5, 'Hyperminer', '120,000 a minute on a normal node'],
  ['HyperResourceWellPressurizer', 3, 'Hyper Resource Well Pressurizer', '15,000 m³ a minute per extractor'],
  ['HyperOilExtractor', 2, 'Hyper Oil Extractor', '6,000 m³ a minute on a normal node'], ['HyperWaterExtractor', 1, 'Hyper Water Extractor', '2,400 m³ a minute'],
  ['HyperWaterCollector', 2, 'Hyper Water Collector', '6,000 m³ of water a minute, anywhere'], ['HyperNitrogenCollector', 4, 'Hyper Nitrogen Collector', '30,000 m³ of nitrogen a minute, anywhere']], 270, 170);
const POWER = await lineup([['HyperCoalGenerator', 0, 'Hyper Coal Generator', '750 MW, 10× vanilla'], ['HyperFuelGenerator', 2, 'Hyper Fuel Generator', '12,500 MW, 50× vanilla'],
  ['HyperNuclearPowerPlant', 5, 'Hyper Nuclear Power Plant', '625,000 MW, 250× vanilla'], ['HyperGeothermalGenerator', 6, 'Hyper Geothermal Generator', 'the power you type, up to 250×']], 400, 200);
const SINK = await lineup(RATES.map((r, t) => ['HyperAwesomeSink', t, '', `${r} items a minute`]), 195, 150);
const STORAGE = await lineup(['1,000', '2,500', '5,000', '10,000', '17,500', '25,000', 'up to 25,000'].map((m, t) => ['HyperPowerStorage', t, '', `${m} MWh`]), 195, 150);
const css = `@font-face{font-family:Plate;src:url(data:font/ttf;base64,${await b64(FONT)});font-weight:700}
*{box-sizing:border-box}body{margin:0;overflow:hidden;font-family:Arial,sans-serif;
background:#1a2733;background-image:linear-gradient(rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.06) 1px,transparent 1px),linear-gradient(rgba(255,255,255,.025) 1px,transparent 1px),linear-gradient(90deg,rgba(255,255,255,.025) 1px,transparent 1px);background-size:100px 100px,100px 100px,20px 20px,20px 20px}
img{filter:drop-shadow(0 14px 18px rgba(0,0,0,.45))}.t{font:700 66px/1 Plate;color:#f2f4f6;text-shadow:0 4px 10px #0009}`;
const pages = {
  'banner.png': [1600, 400, `<div style="display:flex;align-items:center;justify-content:space-between;height:100%;padding:0 40px 0 90px">
    <div><div style="font:700 14px Plate;letter-spacing:.3em;color:#7f97aa;margin-bottom:18px">SCHEMATIC // PRODUCTION</div>
      <div style="font:700 88px/1 Plate;letter-spacing:.055em;color:#f2f4f6">HYPERMACHINES</div>
      <div style="white-space:nowrap;font-size:26px;color:#c9d6e0;margin-top:20px">Every machine and generator. Up to 240,000 items a minute.</div>
      <div style="height:6px;width:340px;margin-top:22px;border-radius:3px;background:linear-gradient(90deg,${rainbow})"></div></div>
    <div style="display:flex;align-items:flex-end;height:330px;margin-top:20px">
      <img src="${MIN}" style="height:320px;margin-right:-50px"><img src="${SME}" style="height:190px;margin-right:-20px;position:relative;z-index:1">
      <img src="${NUC}" style="height:230px;margin-right:-15px"><img src="${REF}" style="height:250px"></div></div>`],
  'lineup-tiers.png': [860, 440, TIERS],
  'lineup-production.png': [860, 520, PRODUCTION],
  'lineup-fluids.png': [860, 520, FLUIDS],
  'lineup-extractors.png': [860, 520, EXTRACTORS],
  'lineup-power.png': [860, 600, POWER],
  'lineup-sink.png': [860, 460, SINK],
  'lineup-storage.png': [860, 460, STORAGE],
  'logo.png': [512, 512, `<div style="position:relative;height:100%">
    <div class=t style="position:absolute;top:26px;width:100%;text-align:center;font-size:56px">HYPERMACHINES</div>
    <img src="${SME}" style="position:absolute;left:14px;top:96px;width:300px">
    <img src="${CON}" style="position:absolute;right:10px;top:170px;width:240px">
    <div class=t style="position:absolute;bottom:26px;width:100%;text-align:center;font-size:52px;white-space:nowrap">UP TO 240k IPM!</div></div>`],
};
const browser = await chromium.launch(env.CHROME ? {executablePath: env.CHROME} : {});
for (const [name, [width, height, body]] of Object.entries(pages)) {
  const page = await browser.newPage({viewport: {width, height}, deviceScaleFactor: 2});
  await page.setContent(`<style>${css}body{width:${width}px;height:${height}px}</style>${body}`);
  await page.evaluate(() => document.fonts.ready);
  await page.screenshot({path: media + name});
  await page.close();
}
await browser.close();
console.log('banner, lineups and logo written to', media);
