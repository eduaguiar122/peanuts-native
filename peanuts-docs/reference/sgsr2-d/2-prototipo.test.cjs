// Flow tests for 2-prototipo.html (Playwright's Chromium): node 2-prototipo.test.cjs
const { chromium } = require('playwright');
const path = require('path');
const url = 'file://' + path.join(__dirname, '2-prototipo.html');
let fails = 0;
function check(name, cond, detail) { console.log((cond ? 'ok   ' : 'FAIL ') + name + (cond ? '' : '  ' + JSON.stringify(detail))); if (!cond) fails++; }

(async () => {
  const browser = await chromium.launch();
  for (const vp of [{ width: 1280, height: 800 }, { width: 375, height: 740 }, { width: 740, height: 375 }]) {
    const page = await browser.newPage({ viewport: vp });
    const errors = []; page.on('pageerror', e => errors.push(String(e)));
    await page.goto(url);
    const tag = vp.width + 'x' + vp.height + ' ';
    const env = () => page.textContent('#env');
    const status = () => page.textContent('#status');

    check(tag + 'default is the game scale, switch off', (await env()).trim() === 'DM_VK_SGSR2=0' && /Game/.test(await status()), await env());
    await page.check('input[value=gsr2]');
    check(tag + 'GSR 2 at 810p: switch on, default tune', (await env()) === 'DM_VK_SGSR2=1\nDM_VK_GSR2_CLARITY=2\nDM_VK_DLSS_SHARP=15\nDM_VK_SGSR2_JITTER=0', await env());
    check(tag + 'sliders shown', await page.isVisible('#clarity') && (await page.textContent('#clarity-name')) === 'Balanced');
    await page.selectOption('#scale', '1');
    check(tag + 'refused at 1x with the reason', (await env()).startsWith('DM_VK_SGSR2=0') && await page.isVisible('#scale-msg') && /1x/.test(await page.textContent('#scale-msg')) && /needs 810p/.test(await status()), await status());
    await page.selectOption('#scale', '810p-1080p');

    const sim = (scene, mhz) => page.evaluate(([s, m]) => { const r = window.proto.simulate([{ scene: s, mhz: m, frames: 300 }]); return { ran: r.st.ran, resets: r.st.resets, fall: r.st.fallbacks, guard: r.st.guarded, counts: r.st.counts, below: r.below }; }, [scene, mhz]);
    let r = await sim('explore', 422);
    check(tag + 'exploration at 422 MHz: GSR 2 on almost every frame, no guard', r.ran >= 290 && r.guard === 0 && r.below === 0, r);
    r = await sim('explore', 366);
    check(tag + '366 MHz: the guard pauses GSR 2 within 2 s', r.guard >= 230 && r.ran <= 60 && /paused/.test(await status()), r);
    r = await page.evaluate(() => { const x = window.proto.simulate([{ scene: 'explore', mhz: 1000, frames: 300 }, { scene: 'explore', mhz: 366, frames: 300 }, { scene: 'explore', mhz: 834, frames: 300 }]); return { ran: x.st.ran, guard: x.st.guarded, counts: x.st.counts, tail: [...document.querySelectorAll('#strip i')].filter(e => e.className === 'ran').length }; });
    check(tag + 'heat cycle: pauses at 366, resumes at 834; one reset for the resume, one for the camera miss', r.guard > 200 && r.tail >= 58 && r.counts.reset_resume === 1 && r.counts.reset_gap === 1, r);
    r = await sim('combat', 834);
    check(tag + 'combat with dynamic resolution keeps the history (no size resets)', r.ran >= 290 && !r.counts.reset_size, r);
    r = await sim('cut', 834);
    check(tag + 'camera cuts reset the history once per cut', r.counts.reset_cut === 3, r);
    r = await sim('menu', 834);
    check(tag + 'menus: the game scale while there is no 3D scene', r.counts.producer === 180 && r.counts.reset_gap === 2 && /mostly idle/.test(await status()), r);
    r = await sim('reader', 834);
    check(tag + 'a reader that anti-aliases is left to the game (R16)', r.counts.reader_aa === 300 && r.ran === 0, r);
    check(tag + 'log line every 300 frames', (await page.textContent('#log')).split('\n').filter(Boolean).length === 1);

    const overflow = await page.evaluate(() => document.documentElement.scrollWidth > window.innerWidth + 1);
    check(tag + 'no horizontal overflow', !overflow);
    await page.focus('input[value=game]'); await page.keyboard.press('ArrowDown');
    check(tag + 'keyboard moves the Upscaler choice', await page.isChecked('input[value=gsr2]'));
    check(tag + 'no page errors', errors.length === 0, errors);
    await page.close();
  }
  await browser.close();
  console.log(fails ? fails + ' failed' : 'all passed');
  process.exit(fails ? 1 : 0);
})();
