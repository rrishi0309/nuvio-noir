// Run the script that actually ships in the TV binary, with no browser or network.
// Write only a synthetic encrypted submission to stdout for the C endpoint test.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const { webcrypto } = require('node:crypto');
const js = fs.readFileSync('src/core/phone_gemini_js.h', 'utf8').trim().split('\n')
  .slice(2).map(line => JSON.parse(line.replace(/;$/, ''))).join('');
const pathname = '/t/' + 'aa'.repeat(16) + '/gemini';
const secret = 'ab'.repeat(32);
function load(hash) {
  const form = { setup: {}, key: { focus() {} }, send: { disabled: true }, requests: [],
    status: { dataset: { expired: 'expired', invalid: 'invalid', sent: 'sent', busy: 'busy' } } };
  vm.runInNewContext(js, {
    crypto: { getRandomValues: b => webcrypto.getRandomValues(b) },
    TextEncoder, Uint8Array, location: { hash, pathname },
    document: { getElementById: id => form[id] },
    history: { replaceState: (_, __, path) => { form.replaced = path; } },
    window: { addEventListener: (name, callback) => { form[name] = callback; } },
    fetch: async (url, options) => { form.requests.push({url, ...options}); return {status: 204}; }
  });
  assert.equal(form.replaced, pathname);
  return form;
}
(async () => {
  assert.equal(load('').status.textContent, 'expired');
  const closed = load('#' + secret);
  closed.pagehide();
  assert(closed.send.disabled && closed.key.disabled);
  const f = load('#' + secret);
  const submit = () => f.setup.onsubmit({preventDefault() {}});
  f.key.value = 'too short';
  await submit();
  assert.equal(f.status.textContent, 'invalid');
  assert.equal(f.requests.length, 0);
  const value = 'fixture_key_1234567890_AB';
  f.key.value = '  ' + value + ' ';
  await Promise.all([submit(), submit()]);
  assert.equal(f.status.textContent, 'sent');
  assert(f.send.disabled && f.key.disabled && !f.key.value);
  assert.equal(f.requests.length, 1);
  const req = f.requests[0];
  assert.equal(req.url, pathname + '/set');
  assert.equal(req.method, 'POST');
  assert.equal(req.redirect, 'error');
  assert.equal(req.referrerPolicy, 'no-referrer');
  assert(!JSON.stringify(req).includes(value) && !JSON.stringify(req).includes(secret));
  assert.match(req.body, /^[a-f0-9]+$/);
  process.stdout.write(req.body);
})().catch(err => { console.error(err); process.exitCode = 1; });
