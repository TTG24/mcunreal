/* The feedback form. It sends what stands in the form to this website when "Send" is pressed, and nothing else. Nothing is stored in the browser. */
(function () {
  'use strict';
  var MOST = 2000, WAIT = 15000; // the server takes 8 KB: 2000 characters of any language fit
  var $ = function (id) { return document.getElementById(id); };
  var form = $('feedback'), text = $('text'), contact = $('contact'), version = $('version'), count = $('count'), send = $('send'), state = $('state'), more = $('more');
  var kinds = Array.prototype.slice.call(form.querySelectorAll('[name=kind]')), busy = false, id = '';

  // a random number to name the message by; it stays the same when the same message is tried again
  function number() { var abc = '23456789ABCDEFGHJKMNPQRSTVWXYZ', r = crypto.getRandomValues(new Uint8Array(8)), s = ''; for (var i = 0; i < 8; i++) s += (i === 4 ? '-' : '') + abc[r[i] % abc.length]; return s; }
  // without control characters and broken halves of characters
  function clean(s) { return s.replace(/\r\n?/g, '\n').replace(/[\p{Cc}\p{Cs}]/gu, function (c) { return c === '\n' || c === '\t' ? c : ''; }).trim(); }
  function kind() { var k = kinds.filter(function (r) { return r.checked; })[0]; return k ? k.value : ''; }

  function counted() {
    var n = text.value.length, over = n > MOST;
    count.textContent = over ? (n - MOST) + ' characters too many' : n + ' of ' + MOST + ' characters';
    count.classList.toggle('over', over);
  }
  function complain(box, field, words) { box.textContent = words; box.hidden = !words; if (words) field.setAttribute('aria-invalid', 'true'); else field.removeAttribute('aria-invalid'); }
  function kindRight() { var bad = !kind(); $('kind-no').hidden = !bad; return !bad; }
  function textRight() {
    var words = !clean(text.value) ? 'Please write something first.' : text.value.length > MOST ? 'This is too long. Please shorten it to ' + MOST + ' characters.' : '';
    complain($('text-no'), text, words); return !words;
  }
  function say(words, bad) { state.className = words ? (bad ? 'bad' : 'good') : ''; state.textContent = words; }
  function sending(on) {
    busy = on; send.setAttribute('aria-disabled', on); send.textContent = on ? 'Sending…' : 'Send'; // not "disabled": that would throw the keyboard focus away
    [text, contact, version].forEach(function (f) { f.readOnly = on; });
  }

  var LOST = ' Your text is still here.', GITHUB = ' You can also write on GitHub, in public.';
  function why(status) {
    if (status === 429) return 'Many messages are coming in right now. Please try again in a few minutes.' + LOST;
    if (status === 503 || status === 404) return 'We take no feedback at the moment. Please try again later.' + LOST + GITHUB;
    if (status === 413) return 'The message is too long for the website. Please shorten it.' + LOST;
    return 'The website did not take the message (answer ' + status + ').' + LOST + GITHUB;
  }

  form.addEventListener('submit', function (e) {
    e.preventDefault(); if (busy) return; say('');
    var a = kindRight(), b = textRight(); if (!a) { kinds[0].focus(); return; } if (!b) { text.focus(); return; }
    if (!id) id = number();
    var m = { format: 1, id: id, kind: kind(), text: clean(text.value) }, c = clean(contact.value), v = clean(version.value); if (c) m.contact = c; if (v) m.version = v;
    var stop = new AbortController(), late = false, timer = setTimeout(function () { late = true; stop.abort(); }, WAIT);
    sending(true); say('Sending…');
    fetch('/api/feedback', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-MCUnreal': 'feedback-1' }, body: JSON.stringify(m), credentials: 'omit', cache: 'no-store', redirect: 'error', signal: stop.signal }).then(function (r) {
      if (r.status !== 204) { say(why(r.status), true); return; }
      say('Thank you, your message has arrived. Its number is ' + id + '. With this number you can ask us to delete it.');
      form.reset(); id = ''; counted(); form.hidden = true; more.hidden = false; $('again').focus();
    }, function () {
      say((late ? 'The website does not answer, so we cannot say whether the message arrived.' : 'The website cannot be reached, so the message has probably not arrived.') + LOST, true);
    }).then(function () { clearTimeout(timer); sending(false); });
  });
  $('again').addEventListener('click', function () { say(''); more.hidden = true; form.hidden = false; kinds[0].focus(); });
  text.addEventListener('input', function () { counted(); if (text.hasAttribute('aria-invalid')) textRight(); });
  kinds.forEach(function (r) { r.addEventListener('change', kindRight); });

  // the game's buttons lead to feedback#bug and feedback#idea: the kind is chosen already
  kinds.forEach(function (r) { if (location.hash === '#' + r.value) r.checked = true; });
  $('nojs').hidden = true; form.hidden = false; counted(); // the browser may have kept the text after a reload
}());
