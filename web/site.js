// API++'s pages' script (built into apipp; docs/web.md). The pages work
// without it; with it, the search form shows the chosen kind's filters
// only, the tab list follows the mode, search results are sorted and
// paged here, in the browser (the server sends them all at once), a
// leaderboard is paged here too (its runs asked for in blocks as the pages
// need them), and the Config box's palette is set as soon as it is picked.
(function () {
	'use strict';

	function each(list, f) {
		Array.prototype.forEach.call(list, f);
	}

	function number(n) {
		return n.toLocaleString('en-US');
	}

	// The search form.
	function setUpForm() {
		var kind = document.getElementById('search-in');
		if (!kind) {
			return;
		}
		// The rows of the other kinds hidden, their fields disabled (not sent).
		function show() {
			each(document.querySelectorAll('tr[data-for]'), function (row) {
				var on = row.getAttribute('data-for') === kind.value;
				row.hidden = !on;
				each(row.querySelectorAll('input, select'), function (field) {
					field.disabled = !on;
				});
			});
		}
		kind.addEventListener('change', show);
		window.addEventListener('pageshow', show); // (a page restored by Back)
		show();

		// The levels' tabs: those of the chosen mode.
		var tab = document.getElementById('search-tab');
		var mode = document.getElementById('search-level-mode');
		if (tab && mode) {
			var tabs = JSON.parse(tab.getAttribute('data-tabs'));
			mode.addEventListener('change', function () {
				var keep = tab.value;
				tab.textContent = '';
				tab.add(new Option('any', ''));
				each(tabs[mode.value || 'any'], function (t) {
					tab.add(new Option(t[1], t[0], false, t[0] === keep));
				});
			});
		}

		// Empty fields are not sent (shorter addresses).
		var form = document.getElementById('search');
		form.addEventListener('submit', function () {
			each(document.querySelectorAll('[form="search"]'), function (field) {
				if ((field.tagName === 'INPUT' || field.tagName === 'SELECT') && field.value === '') {
					field.disabled = true;
				}
			});
		});
	}

	// A pager in `cell`: first, prev, "a-b of n (page p of m)", next, last;
	// a page to go to; rows per page (10 to 100). The controls change
	// state.page and state.size, then call changed(); the caller keeps
	// state.pages and calls the returned show(from, to, count, note) to
	// write the pager's text (`note` instead of it: "loading...").
	function makePager(cell, state, changed) {
		function control(label, go) {
			var a = document.createElement('a');
			a.href = '#';
			a.textContent = label;
			a.addEventListener('click', function (e) {
				e.preventDefault();
				go();
				changed();
			});
			cell.appendChild(a);
			return a;
		}
		function input(value, min, title) {
			var field = document.createElement('input');
			field.type = 'number';
			field.min = min;
			field.value = value;
			field.title = title;
			return field;
		}
		function text(t) {
			var span = document.createElement('span');
			span.textContent = t;
			return span;
		}
		var first = control('first', function () { state.page = 0; });
		var prev = control('prev', function () { state.page--; });
		var info = text('');
		cell.appendChild(info);
		var next = control('next', function () { state.page++; });
		var last = control('last', function () { state.page = state.pages - 1; });
		var jump = input(1, 1, 'the page to go to');
		var go = document.createElement('button');
		go.type = 'button';
		go.textContent = 'go';
		var perPage = input(state.size, 10, 'rows per page, 10 to 100');
		perPage.max = 100;
		each([text('page '), jump, go, text(' per page '), perPage], function (e) {
			cell.appendChild(e);
		});
		function jumpTo() {
			var n = parseInt(jump.value, 10);
			if (!isNaN(n)) {
				state.page = n - 1;
			}
			changed();
		}
		go.addEventListener('click', jumpTo);
		jump.addEventListener('keydown', function (e) {
			if (e.key === 'Enter') {
				jumpTo();
			}
		});
		perPage.addEventListener('change', function () {
			var n = parseInt(perPage.value, 10);
			var top = state.page * state.size; // the first row shown stays on the page
			state.size = isNaN(n) ? 20 : Math.min(100, Math.max(10, n));
			perPage.value = state.size;
			state.page = Math.floor(top / state.size);
			changed();
		});
		return function show(from, to, count, note) {
			info.textContent = ' ' + (note || (count ? number(from + 1) + '-' + number(to) + ' of ' + number(count) : 'none') +
				' (page ' + number(state.page + 1) + ' of ' + number(state.pages) + ')') + ' ';
			jump.max = state.pages;
			jump.value = state.page + 1;
			each([first, prev], function (a) {
				a.className = state.page === 0 ? 'off' : '';
			});
			each([next, last], function (a) {
				a.className = state.page === state.pages - 1 ? 'off' : '';
			});
		};
	}

	// The search results: sorted by a click on a column's header, paged.
	function setUpResults() {
		var table = document.getElementById('results');
		if (!table || !table.tBodies.length) {
			return;
		}
		var body = table.tBodies[0];
		var rows = Array.prototype.slice.call(body.rows);
		var heads = table.tHead.rows[1].cells;
		var state = {page: 0, size: parseInt(table.tHead.rows[1].getAttribute('data-page'), 10) || 20, pages: 1};
		var column = 0, descending = false;
		if (!rows.length) {
			return;
		}
		each(rows, function (r, i) {
			r.order = i; // the server's: by id
		});
		var cell = table.createTFoot().insertRow().insertCell();
		cell.colSpan = heads.length;
		cell.className = 'bar pager';
		var show = makePager(cell, state, draw);

		function draw() {
			state.pages = Math.max(1, Math.ceil(rows.length / state.size));
			state.page = Math.min(Math.max(state.page, 0), state.pages - 1);
			var from = state.page * state.size, to = Math.min(rows.length, from + state.size);
			each(rows, function (r, i) {
				r.hidden = i < from || i >= to;
			});
			show(from, to, rows.length);
		}

		function key(row, c) {
			var td = row.cells[c];
			var v = td.getAttribute('data-v');
			return v !== null ? v : td.textContent;
		}
		function sortBy(c) {
			descending = c === column ? !descending : false;
			column = c;
			var numeric = heads[c].getAttribute('data-sort') === 'num';
			var sign = descending ? -1 : 1;
			rows.sort(function (a, b) {
				var ka = key(a, c), kb = key(b, c);
				var d = numeric ? parseFloat(ka) - parseFloat(kb)
					: ka.localeCompare(kb, undefined, {sensitivity: 'base', numeric: true});
				return sign * d || a.order - b.order; // equal ones by id
			});
			each(rows, function (r) {
				body.appendChild(r);
			});
			mark();
			state.page = 0;
			draw();
		}
		function mark() {
			each(heads, function (th, i) {
				th.className = i === column ? (descending ? 'desc' : 'asc') : '';
			});
		}
		each(heads, function (th, i) {
			th.tabIndex = 0;
			th.title = 'sort by ' + th.textContent;
			th.addEventListener('click', function () {
				sortBy(i);
			});
			th.addEventListener('keydown', function (e) {
				if (e.key === 'Enter' || e.key === ' ') {
					e.preventDefault();
					sortBy(i);
				}
			});
		});
		mark();
		draw();
	}

	// A leaderboard: by rank, paged here. The page comes with one block of
	// runs (ranks from a multiple of the block size); the others are asked
	// for when a page needs them (/level/N/scores?from=R&count=B, rows as
	// the page has them), and the blocks either side of the page ahead of
	// time, so that next and prev do not wait. At most kKept blocks are
	// kept: those farthest from the page go first.
	function setUpBoard() {
		var table = document.getElementById('board');
		if (!table || !table.tBodies.length || !table.tFoot) {
			return;
		}
		var kKept = 50;
		var head = table.tHead.rows[1];
		var attr = function (name) {
			return parseInt(head.getAttribute(name), 10) || 0;
		};
		var src = head.getAttribute('data-src');
		var block = attr('data-block') || 100, total = attr('data-total');
		var state = {page: 0, size: attr('data-page') || 20, pages: 1};
		state.page = Math.floor(attr('data-start') / state.size);
		var body = table.tBodies[0];
		var rows = {};      // by rank
		var blocks = {};    // by block: 'loading', 'loaded' or 'failed'
		function keep(tr) {
			rows[parseInt(tr.getAttribute('data-rank'), 10)] = tr;
		}
		each(Array.prototype.slice.call(body.rows), keep);
		blocks[Math.floor(attr('data-from') / block)] = 'loaded';
		var cell = table.tFoot.rows[0].cells[0];
		cell.textContent = ''; // (the links for pages without the script)
		var show = makePager(cell, state, draw);

		function load(b) {
			if (b < 0 || b * block >= total || blocks[b]) {
				return;
			}
			blocks[b] = 'loading';
			fetch(src + '?from=' + b * block + '&count=' + block).then(function (response) {
				if (!response.ok) {
					throw new Error('HTTP ' + response.status);
				}
				return response.text();
			}).then(function (html) {
				var got = new DOMParser().parseFromString(html, 'text/html').querySelector('table');
				total = parseInt(got.getAttribute('data-total'), 10) || 0;
				each(Array.prototype.slice.call(got.tBodies[0].rows), function (tr) {
					keep(document.importNode(tr, true));
				});
				blocks[b] = 'loaded';
				forget();
				draw();
			}).catch(function () {
				blocks[b] = 'failed';
				draw();
			});
		}
		function forget() {
			var here = Math.floor(state.page * state.size / block);
			var loaded = Object.keys(blocks).filter(function (k) {
				return blocks[k] === 'loaded';
			}).map(Number).sort(function (a, b) {
				return Math.abs(b - here) - Math.abs(a - here);
			});
			loaded.slice(0, Math.max(0, loaded.length - kKept)).forEach(function (k) {
				delete blocks[k];
				for (var r = k * block; r < (k + 1) * block; r++) {
					delete rows[r];
				}
			});
		}
		function draw() {
			state.pages = Math.max(1, Math.ceil(total / state.size));
			state.page = Math.min(Math.max(state.page, 0), state.pages - 1);
			var from = state.page * state.size, to = Math.min(total, from + state.size);
			var waiting = false, failed = false;
			for (var b = Math.floor(from / block); from < to && b <= Math.floor((to - 1) / block); b++) {
				if (blocks[b] === 'failed') {
					failed = true;
					delete blocks[b]; // (asked for again at the next try)
				} else if (blocks[b] !== 'loaded') {
					waiting = true;
					load(b);
				}
			}
			if (!waiting && !failed) {
				body.textContent = '';
				for (var r = from; r < to; r++) {
					if (rows[r]) {
						body.appendChild(rows[r]);
					}
				}
				load(Math.floor(from / block) - 1);
				load(Math.floor(Math.max(from, to - 1) / block) + 1);
				history.replaceState(null, '', location.pathname + (from ? '?from=' + from : ''));
			}
			show(from, to, total, waiting ? 'loading...' : failed ? 'the runs could not be read: try again' : '');
		}
		draw();
	}

	// The Config box: no button needed.
	function setUpConfig() {
		var palette = document.getElementById('config-palette');
		var button = document.getElementById('config-set');
		if (!palette || !button) {
			return;
		}
		button.hidden = true;
		palette.addEventListener('change', function () {
			palette.form.submit();
		});
	}

	setUpForm();
	setUpResults();
	setUpBoard();
	setUpConfig();
})();
