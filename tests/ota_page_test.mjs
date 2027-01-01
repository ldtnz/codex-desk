// Exercise the script that is actually embedded in the device without using a network or browser.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';
import { setImmediate as tick } from 'node:timers/promises';

const html = readFileSync(new URL('../main/ota.html', import.meta.url), 'utf8');
assert.ok(html.startsWith('<title>'));
assert.ok(html.trimEnd().endsWith('</html>'));
const script = html.match(/<script>([\s\S]+?)<\/script>/)[1];

function page(ap = '0', latest) {
  const elements = {};
  for (const [, id] of html.matchAll(/ id="(\w+)"/g)) {
    elements[id] = { setAttribute(key, value) { this[key] = value; }, classList: new Set() };
    elements[id].classList.remove = elements[id].classList.delete;
  }
  const document = {
    querySelector(selector) {
      assert.equal(selector, 'meta[name=desk]');
      return { dataset: { ap, version: '1.3.0', token: 'test', latest } };
    },
    getElementById: id => elements[id]
  };
  const requests = [];
  class Request {
    upload = {};
    headers = {};
    open(method, path) {
      assert.equal(method, 'POST');
      this.path = path;
    }
    setRequestHeader(key, value) { this.headers[key] = value; }
    send(data) { this.body = data; requests.push(this); }
    reply(status, text = '') { this.status = status; this.responseText = text; this.onload(); }
  }
  runInNewContext(script, { document, XMLHttpRequest: Request });
  async function pick(...files) {
    elements.file.files = files;
    await elements.file.onchange();
  }
  async function drop(...files) {
    let prevented = false;
    elements.drop.ondrop({ preventDefault() { prevented = true; }, dataTransfer: { files } });
    assert.ok(prevented);
    await tick();
  }
  return { ...elements, requests, pick, drag: drop };
}

for (const latest of [undefined, '', '1.3.0', '1.2.99', '1.3', 'v1.4.0', '1.4.0-beta', '1.04.0',
                      '1.4.4294967296', '1.4.0/other', '1.4.0?x', 'https://example.com']) {
  const ui = page('0', latest);
  assert.equal(ui.download.hidden, true);
  assert.equal(ui.download.href, undefined);
  assert.equal(ui.requests.length, 0);
}
assert.equal(page('1', '1.4.0').download.hidden, true);
{
  const ui = page('0', '1.10.0');
  assert.equal(ui.download.hidden, false);
  assert.match(ui.download.textContent, /Download v1\.10\.0/);
  assert.equal(ui.download.href, 'https://github.com/ldtnz/codex-desk/releases/download/v1.10.0/Codex-Desk-1.10.0-OTA.bin');
  assert.equal(ui.requests.length, 0);
  assert.equal(ui.start.disabled, true);
  await ui.pick(image());
  const sent = ui.start.onclick();
  assert.equal(ui.download.hidden, true);
  assert.match(ui.status.textContent, /BOOT/);
  ui.requests[0].reply(408);
  await sent;
  assert.equal(ui.download.hidden, false);
}

function image({ name = 'ota.bin', version = '1.10.0', project = 'codex-desk', chip = 13, size = 8192 } = {}) {
  const bytes = Buffer.alloc(size);
  bytes[0] = 0xe9;
  bytes.writeUInt16LE(chip, 12);
  bytes.writeUInt32LE(0xabcd5432, 32);
  bytes.write(version, 48);
  bytes.write(project, 80);
  return new File([bytes], name);
}

for (const options of [{ name: 'desk.HEX' }, { name: 'a.txt' }, { version: '1.3' }, { version: '1.3.0' },
                       { version: '0.9.9' }, { version: '1.2.99' }, { project: 'other' }, { chip: 2 },
                       { size: 4096 }, { size: 8193 }, { size: 0x271000 }]) {
  const ui = page();
  await ui.pick(image());
  assert.equal(ui.start.disabled, false);
  await ui.pick(image(options));
  assert.equal(ui.start.disabled, true);
  assert.equal(ui.status.className, 'error');
  if (options.name === 'desk.HEX') assert.match(ui.status.textContent, /USB/);
  await ui.start.onclick();
  assert.equal(ui.requests.length, 0);
}

for (const ap of ['1','0']) {
  const ui = page(ap);
  const selected = image({ name: '<img src=x>.BIN' });
  assert.equal(ui.title.textContent, 'Update firmware');
  assert.equal(ui.back.textContent, 'Back to Wi-Fi settings');
  assert.equal(ui.back.hidden, ap !== '1');
  assert.match(ui.installed.textContent, /1\.3\.0/);
  await ui.drag(selected, selected);
  assert.equal(ui.start.disabled, true);
  await ui.drag(selected);
  assert.match(ui.detail.textContent, /1\.10\.0/);
  assert.equal(ui.name.textContent, selected.name);
  const sent = ui.start.onclick();
  assert.equal(ui.start.disabled, true);
  assert.equal(ui.file.disabled, true);
  assert.equal(ui.back.hidden, true);
  assert.equal(ui.status.textContent.includes('BOOT'), ap === '0');
  await ui.drag(image({ name: 'replacement.bin' }));
  await ui.start.onclick();
  assert.equal(ui.requests.length, 1);
  const [auth] = ui.requests;
  assert.equal(auth.path, '/authorize');
  assert.equal(auth.headers['X-Desk-Token'], 'test');
  assert.equal(auth.body, null);
  assert.ok(auth.timeout > 30000);
  auth.reply(200, 'a35f\n');
  await tick();
  const upload = ui.requests[1];
  assert.equal(upload.path, '/update');
  assert.deepEqual(upload.headers, {
    'X-Desk-Token': 'test', 'X-Desk-Ticket': 'a35f', 'Content-Type': 'application/octet-stream'
  });
  assert.equal(upload.body, selected);
  upload.upload.onprogress({ loaded: 4096 });
  assert.equal(ui.progress.value, 50);
  upload.upload.onload();
  assert.equal(ui.progress.value, 100);
  assert.match(ui.status.textContent, /signature/);
  upload.reply(200);
  await sent;
  assert.match(ui.start.textContent, /Restarting/);
  assert.equal(ui.file.disabled, true);
  assert.equal(ui.start.disabled, true);
}

for (const status of [403, 408, 409, 200]) {
  const ui = page();
  await ui.pick(image());
  const sent = ui.start.onclick();
  ui.requests[0].reply(status, 'not a ticket');
  await sent;
  assert.equal(ui.requests.length, 1);
  assert.equal(ui.status.className, 'error');
  if (status === 408) assert.match(ui.status.textContent, /Confirmation timed out/);
  assert.equal(ui.start.disabled, false);
}

for (const status of [400, 403, 409, 422, 500, 0]) {
  const ui = page('1');
  await ui.pick(image());
  const sent = ui.start.onclick();
  ui.requests[0].reply(200, 'abcd');
  await tick();
  const update = ui.requests[1];
  if (status) update.reply(status);
  else update.onerror();
  await sent;
  assert.equal(ui.status.className, 'error');
  if (status === 422) assert.match(ui.status.textContent, /Invalid signature/);
  assert.equal(ui.back.hidden, false);
  assert.equal(ui.progress.hidden, true);
  assert.equal(ui.start.disabled, false);
  const retry = ui.start.onclick();
  assert.equal(ui.requests[2].path, '/authorize');
  ui.requests[2].ontimeout();
  await retry;
}
console.log('OTA page tests passed');
