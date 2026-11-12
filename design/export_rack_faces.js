// Max Virtual Mix Rack (306): the app's face pictures from design/max_rack_char.html in its BG mode (everything static;
// knob bodies, needles, lit LEDs and the toggle lever are drawn by the app) at 2x, and their places as JSON.
// node design/export_rack_faces.js   ->  resources/rackfaces/<module>.png, design/rack_faces_spec.json
const { chromium } = require('playwright');
const path = require('path'), fs = require('fs');
const ids = ['VCC_Channel', 'FG-S', 'FG-N', 'FG-Stress', 'Revival', 'Trimmer', 'VCC_MixBuss', 'FG-116', 'FG-116_Modern', 'FG-116_Vintage', 'FG-2A', 'FG-401', 'Custom_Opto', 'U73b', 'The_Monster', 'Hollywood', 'London', 'New_York', 'FG-A', 'CS-EQ', 'CS-Lift', 'AirEQ_Air', 'AirEQ_Earth', 'Gate_Classic', 'Gate_Drums', 'FG-Bomber', 'FG-73', 'FG-76', 'Blackbird_Studio', 'Classic_Instruments', 'Classic_Tubes'];
(async () => {
  const b = await chromium.launch(); const p = await b.newPage({ viewport: { width: 8000, height: 600 }, deviceScaleFactor: 2 });
  await p.goto('file://' + path.resolve(__dirname, 'max_rack_char.html') + '?bg'); await p.waitForTimeout(600);
  await p.evaluate(() => { document.documentElement.style.background = 'transparent'; document.body.style.background = 'transparent'; });
  const faces = await p.$$('.face');
  for (let i = 0; i < faces.length && i < ids.length; ++i) await faces[i].screenshot({ path: path.resolve(__dirname, '../resources/rackfaces/' + ids[i] + '.png'), omitBackground: true });
  // the mic modules' mics: one picture per mic (?mics), drawn over the face's window by the app
  const pm = await b.newPage({ viewport: { width: 8000, height: 1200 }, deviceScaleFactor: 2 });
  await pm.goto('file://' + path.resolve(__dirname, 'max_rack_char.html') + '?mics'); await pm.waitForTimeout(800);
  await pm.evaluate(() => { document.documentElement.style.background = 'transparent'; document.body.style.background = 'transparent'; document.querySelectorAll('.face').forEach(f => f.style.display = 'none'); });
  fs.mkdirSync(path.resolve(__dirname, '../resources/rackmics'), { recursive: true });
  const mics = [];
  for (const e of await pm.$$('.micpic')) { const id = await e.evaluate(n => n.dataset.id); mics.push(id); await e.screenshot({ path: path.resolve(__dirname, '../resources/rackmics/' + id + '.png'), omitBackground: true }); }
  console.log(mics.length, 'mics');
  const spec = await p.evaluate(() => window.SPEC);
  fs.writeFileSync(path.resolve(__dirname, 'rack_faces_spec.json'), JSON.stringify({ ids, spec }, null, 1));
  console.log(faces.length, 'faces', spec.length, 'items');
  await b.close();
})();
