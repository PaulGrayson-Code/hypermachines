// The README / ficsit.app banner and the 512px logo (docs/media), in the sister mods' style, from render-looks.py's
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
const rainbow = ['#28d7ff', '#ffaa1e', '#ff32c8', '#46ff5a', '#ff3c2d', '#965aff', '#ffffff'].join(',');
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
console.log('banner.png and logo.png written to', media);
