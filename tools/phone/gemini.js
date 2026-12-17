// Local HTTP origins cannot rely on crypto.subtle. Bundle AES-GCM with the form,
// so the browser never fetches scripts from a third party.
import { gcm } from '@noble/ciphers/aes.js';

const key = document.getElementById('key');
const send = document.getElementById('send');
const status = document.getElementById('status');
const path = location.pathname;
const fragment = location.hash.slice(1);
const token = path.split('/')[2];
const hex = bytes => Array.from(bytes, b => b.toString(16).padStart(2, '0')).join('');
const secret = /^[a-f0-9]{64}$/.test(fragment)
  ? Uint8Array.from(fragment.match(/../g), b => parseInt(b, 16)) : null;
history.replaceState(null, '', path);
function finish(message) {
  key.value = '';
  key.disabled = send.disabled = true;
  if (secret) secret.fill(0);
  status.textContent = message;
}
window.addEventListener('pagehide', () => finish(status.dataset.expired));
if (!secret || !/^[a-f0-9]{32}$/.test(token)) {
  finish(status.dataset.expired);
} else {
  send.disabled = false;
  document.getElementById('setup').onsubmit = async event => {
    event.preventDefault();
    if (send.disabled) return;
    const value = key.value.trim();
    if (!/^[a-zA-Z0-9_.-]{20,255}$/.test(value)) {
      status.textContent = status.dataset.invalid;
      key.focus();
      return;
    }
    send.disabled = true;
    status.textContent = status.dataset.busy;
    try {
      const encode = s => new TextEncoder().encode(s);
      const iv = crypto.getRandomValues(new Uint8Array(12));
      const data = gcm(secret, iv, encode(token)).encrypt(encode(value));
      key.value = '';
      const response = await fetch(path + '/set', {
        method: 'POST', credentials: 'omit', redirect: 'error', cache: 'no-store',
        referrerPolicy: 'no-referrer', body: hex(iv) + hex(data)
      });
      finish(response.status === 204 ? status.dataset.sent : status.dataset.expired);
    } catch {
      finish(status.dataset.expired);
    }
  };
}
