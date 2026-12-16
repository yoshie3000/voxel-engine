// Page switching on the address hash, and the creature table.
(function () {
  var pages = Array.prototype.slice.call(document.querySelectorAll('section.page'));
  var links = Array.prototype.slice.call(document.querySelectorAll('nav.rail a'));
  var rail = document.querySelector('nav.rail');

  function show() {
    var id = (location.hash || '#home').slice(1);
    if (!document.getElementById(id) || !document.getElementById(id).classList.contains('page')) id = 'home';
    pages.forEach(function (p) { p.classList.toggle('on', p.id === id); });
    links.forEach(function (a) {
      if (a.getAttribute('href') === '#' + id) a.setAttribute('aria-current', 'page'); else a.removeAttribute('aria-current');
    });
    rail.classList.remove('open');
    window.scrollTo(0, 0);
  }
  window.addEventListener('hashchange', show);
  show();

  document.querySelector('.menu-btn').addEventListener('click', function () { rail.classList.toggle('open'); });

  // Creature table
  var data = window.CREATURES || [];
  var body = document.getElementById('creature-rows');
  var q = document.getElementById('f-name'), lv = document.getElementById('f-level'),
      wh = document.getElementById('f-where'), bd = document.getElementById('f-body');
  var count = document.getElementById('creature-count');

  var bodies = {};
  data.forEach(function (c) { bodies[c.body] = 1; });
  Object.keys(bodies).sort().forEach(function (b) {
    var o = document.createElement('option'); o.value = b; o.textContent = b; bd.appendChild(o);
  });

  function cell(text, cls) { var td = document.createElement('td'); td.textContent = text; if (cls) td.className = cls; return td; }
  function draw() {
    var name = q.value.trim().toLowerCase();
    body.textContent = '';
    var n = 0;
    data.forEach(function (c) {
      if (name && c.n.toLowerCase().indexOf(name) < 0 && c.notes.join(' ').indexOf(name) < 0) return;
      if (lv.value && String(c.lv) !== lv.value) return;
      if (wh.value && c.where.indexOf(wh.value) < 0) return;
      if (bd.value && c.body !== bd.value) return;
      var tr = document.createElement('tr');
      tr.appendChild(cell(c.n));
      tr.appendChild(cell(c.lv, 'num'));
      tr.appendChild(cell(c.hp, 'num'));
      tr.appendChild(cell(c.ac, 'num'));
      tr.appendChild(cell((c.atk >= 0 ? '+' : '') + c.atk + ', ' + c.dmg));
      tr.appendChild(cell(c.body));
      tr.appendChild(cell(c.where.join(', ')));
      tr.appendChild(cell(c.grp, 'num'));
      tr.appendChild(cell(c.notes.join(', ')));
      body.appendChild(tr);
      n++;
    });
    count.textContent = n + ' of ' + data.length + ' creatures shown';
  }
  [q, lv, wh, bd].forEach(function (el) { el.addEventListener('input', draw); });
  draw();
})();
